"""
EBU6470U LiDAR Rover Showcase & Engineering Console Backend.

Provides a unified WebSocket & REST hub for:
1. Live Rover over Bluetooth (COM7 @ 9600) or USB VCP (COM6 @ 115200):
   - Full parser for `AMR ...`, `L <72 hex>` (36-beam live LiDAR), `VIEW`/`VIEW2`,
     `MB 48 ...` (Bluetooth 10 cm wall map), `MAP 96 96 ...` (USB 5 cm OGM), and `BT:` ACKs.
   - Echo-verified command state machine (`S x y` -> wait `BT: START` -> `E x y` -> wait `BT: GOAL` -> `G`).
   - Configurable Auto-Stop safety guardrail (timeout, minimum front clearance, fault bits, optional straight-line yaw limit).
2. C-Sim 50 Hz Real-Time Simulator (`sim_stream.exe` linked with real firmware C stack):
   - Streams 50 Hz 360-deg 72-beam LiDAR rays, dynamic occupancy grid growth, A* paths,
     interactive wall toggling, and reference trajectory generation.
3. Session Recording, Timeline Replay, and L0-L5 Acceptance Snapshot Export.
"""

from __future__ import annotations

import asyncio
import json
import math
import os
import re
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path
from typing import Any, Dict, List, Optional, Set

from fastapi import FastAPI, WebSocket, WebSocketDisconnect
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, JSONResponse
from fastapi.staticfiles import StaticFiles

try:
    import serial
    from serial.tools import list_ports
except ImportError:  # pragma: no cover
    serial = None
    list_ports = None

DASHBOARD_DIR = Path(__file__).resolve().parent.parent
REPO_ROOT = DASHBOARD_DIR.parent
SIM_DIR = DASHBOARD_DIR / "sim_bridge"
SIM_SRC = SIM_DIR / "sim_stream.c"
SIM_EXE = SIM_DIR / ("sim_stream.exe" if os.name == "nt" else "sim_stream")
SESSIONS_DIR = DASHBOARD_DIR / "sessions"
REPORTS_DIR = DASHBOARD_DIR / "reports"
WEB_DIST_DIR = DASHBOARD_DIR / "web" / "dist"

SESSIONS_DIR.mkdir(parents=True, exist_ok=True)
REPORTS_DIR.mkdir(parents=True, exist_ok=True)

MAP_W = 96
MAP_H = 96
MAP_OX = -0.65
MAP_OY = -0.65
MAP_RES = 0.05
HEX_ROW_RE = re.compile(r"^([0-9a-f]{2}) (.+)$")


def rc_to_xy(row: int, col: int) -> tuple[float, float]:
    """Physical maze cell (row 0..4 north->south, col 0..4 west->east) to world metres."""
    c = max(0, min(4, int(col)))
    r = max(0, min(4, int(row)))
    return round((c + 0.5) * 0.70, 2), round((4 - r + 0.5) * 0.70, 2)


def encode_grid_rle(grid: List[str]) -> str:
    if not grid:
        return "9216U"
    out: List[str] = []
    prev = grid[0]
    run = 1
    for ch in grid[1:]:
        if ch == prev and run < 900:
            run += 1
        else:
            out.append(f"{run}{prev}" if run > 1 else prev)
            prev = ch
            run = 1
    out.append(f"{run}{prev}" if run > 1 else prev)
    return "".join(out)


_CACHED_SIM_EXE: Optional[Path] = None
_CACHED_SIM_MTIME: float = 0.0


def ensure_sim_binary() -> Path:
    """Compile sim_stream if missing or older than its C sources (safe even if locked on Windows)."""
    global _CACHED_SIM_EXE, _CACHED_SIM_MTIME
    watched = [
        SIM_SRC,
        REPO_ROOT / "final-amr/firmware/App/Inc/amr_board.h",
        REPO_ROOT / "final-amr/firmware/App/Src/mission.c",
        REPO_ROOT / "final-amr/firmware/App/Src/astar.c",
        REPO_ROOT / "final-amr/firmware/App/Src/ogm.c",
    ]
    latest_src_mtime = max((p.stat().st_mtime for p in watched if p.exists()), default=0.0)
    if _CACHED_SIM_EXE is not None and _CACHED_SIM_EXE.exists() and _CACHED_SIM_MTIME >= latest_src_mtime:
        return _CACHED_SIM_EXE
    need_build = not SIM_EXE.exists() or SIM_EXE.stat().st_mtime < latest_src_mtime
    if not need_build:
        _CACHED_SIM_EXE = SIM_EXE
        _CACHED_SIM_MTIME = SIM_EXE.stat().st_mtime
        return SIM_EXE
    tmp_exe = SIM_EXE.with_name(f"sim_stream_{os.getpid()}.exe" if os.name == "nt" else "sim_stream.tmp")
    rel_exe = os.path.relpath(tmp_exe, REPO_ROOT)
    rel_src = os.path.relpath(SIM_SRC, REPO_ROOT)
    cmd = [
        "gcc",
        "-O2",
        "-Ifinal-amr/firmware/App/Inc",
        "-Ifinal-amr/host/sim",
        rel_src,
        "final-amr/host/sim/sim.c",
        "final-amr/firmware/App/Src/mission.c",
        "final-amr/firmware/App/Src/astar.c",
        "final-amr/firmware/App/Src/ogm.c",
        "final-amr/firmware/App/Src/icp.c",
        "final-amr/firmware/App/Src/dwa.c",
        "-lm",
        "-o",
        rel_exe,
    ]
    try:
        subprocess.run(cmd, cwd=str(REPO_ROOT), check=True)
        try:
            os.replace(tmp_exe, SIM_EXE)
            _CACHED_SIM_EXE = SIM_EXE
        except OSError:
            import atexit

            atexit.register(lambda p=tmp_exe: p.unlink(missing_ok=True))
            _CACHED_SIM_EXE = tmp_exe
        _CACHED_SIM_MTIME = _CACHED_SIM_EXE.stat().st_mtime
        return _CACHED_SIM_EXE
    except subprocess.CalledProcessError:
        if SIM_EXE.exists():
            return SIM_EXE
        raise


def estimate_wheel_targets(v: float, w: float, gain: float) -> tuple[float, float]:
    left = max(-0.74, min(0.74, v - 0.080 * w))
    right = max(-0.74, min(0.74, v + 0.080 * w))
    return round(left * gain, 3), round(right * gain, 3)


def parse_amr_line(line: str) -> Optional[Dict[str, Any]]:
    if not line.startswith("AMR "):
        return None
    kv: Dict[str, str] = {}
    for tok in line.split()[1:]:
        if "=" in tok:
            k, v = tok.split("=", 1)
            kv[k] = v
    if "pose" not in kv:
        return None
    try:
        px, py, pth = (float(v) for v in kv["pose"].split(","))
        cv, cw = (float(v) for v in kv.get("cmd", "0,0").split(","))
        wd_l, wd_r = (float(v) for v in kv.get("wd", "0,0").split(","))
        imu_parts = kv.get("imu", "0/0").split("/")
        lid_parts = kv.get("lid", "0/0/0").split("/")
        knob_parts = kv.get("knob", "0/1000").split("/")
        fs_val = int(kv.get("fs", "0x00"), 16)
        knob_raw = int(knob_parts[0]) if len(knob_parts) > 0 and knob_parts[0] else 0
        knob_permille = int(knob_parts[1]) if len(knob_parts) > 1 and knob_parts[1] else 1000
        knob_state = knob_parts[2] if len(knob_parts) > 2 else None
    except ValueError:
        return None

    icp_acc = 0
    icp_att = 0
    if "icpa" in kv:
        try:
            ip_parts = kv["icpa"].split("/")
            icp_acc = int(ip_parts[0]) if len(ip_parts) > 0 and ip_parts[0] else 0
            icp_att = int(ip_parts[1]) if len(ip_parts) > 1 and ip_parts[1] else 0
        except ValueError:
            icp_acc, icp_att = 0, 0
    rtos_heap: Optional[int] = None
    if "heap" in kv:
        try:
            rtos_heap = int(kv["heap"])
        except ValueError:
            rtos_heap = None

    return {
        "state": kv.get("st", "IDLE"),
        "run": int(kv.get("run", "0")),
        "pose": [px, py, pth],
        "icp": int(kv.get("icp", "0")),
        "icp_accepted": icp_acc,
        "icp_attempts": icp_att,
        "rtos_heap": rtos_heap,
        "map_occ": int(kv.get("map", "0")),
        "path_len": int(kv.get("path", "0")),
        "no_path_s": float(kv.get("np", "0")),
        "diag": int(kv.get("diag", "0")),
        "front": float(kv.get("front", "3.9")),
        "left": float(kv.get("left", "3.9")),
        "right": float(kv.get("right", "3.9")),
        "glo": int(kv.get("glo", "0")),
        "gd": int(kv.get("gd", "0")),
        "scan_pts": int(kv.get("scan", "0")),
        "cmd": [cv, cw],
        "imu_samples": int(imu_parts[0]) if len(imu_parts) > 0 else 0,
        "imu_errors": int(imu_parts[1]) if len(imu_parts) > 1 else 0,
        "gz": float(kv.get("gz", "0")),
        "gpk": float(kv.get("gpk", "0")),
        "imu_bad": int(kv.get("bad", "0")),
        "lid_bytes": int(lid_parts[0]) if len(lid_parts) > 0 else 0,
        "lid_scans": int(lid_parts[1]) if len(lid_parts) > 1 else 0,
        "lid_bad": int(lid_parts[2]) if len(lid_parts) > 2 else 0,
        "gaps": int(kv.get("gaps", "0")),
        "fs": fs_val,
        "fs_hex": f"0x{fs_val:02x}",
        "knob_raw": knob_raw,
        "knob_permille": knob_permille,
        "knob_enabled": knob_state == "1" if knob_state in ("0", "1") else None,
        "estop": int(kv.get("es", "0")),
        "lidar_cut": None if "lf" not in kv else int(kv["lf"]),
        "bench_duty": int(kv["bs"]) if "bs" in kv else None,
        "hz": int(kv.get("hz", "0")),
        "iz_ms": int(kv.get("iz", "0")),
        "oz_ms": int(kv.get("oz", "0")),
        "wd_delta": [wd_l, wd_r],
        "rst": kv.get("rst", "?"),
        "exit_time_s": float(kv.get("et", "0")),
        "return_time_s": float(kv.get("rt", "0")),
    }


def _is_bt_incoming_port(port_info: Any) -> bool:
    hwid = (getattr(port_info, "hwid", "") or "").upper()
    if "BTHENUM" not in hwid:
        return False
    if "000000000000" in hwid:
        return True
    return "LOCALMFG&0000" in hwid and "04260317056E" not in hwid


def _find_bt_outgoing_com(addr_hex: str = "04260317056E") -> Optional[str]:
    if list_ports is None:
        return None
    target = addr_hex.replace(":", "").replace("-", "").upper()
    for p in list_ports.comports():
        hwid = (getattr(p, "hwid", "") or "").upper()
        if "BTHENUM" in hwid and target and target in hwid and not _is_bt_incoming_port(p):
            return str(p.device)
    return None


def _format_bt_mac(addr_hex: str) -> str:
    clean = addr_hex.replace(":", "").replace("-", "").upper()
    if len(clean) == 12:
        return ":".join(clean[i : i + 2] for i in range(0, 12, 2))
    return addr_hex


def parse_l_frame(line: str) -> Optional[List[float]]:
    """Parse 36-beam compressed live LiDAR frame: `L <72 hex chars>`."""
    if not line.startswith("L "):
        return None
    payload = line[2:].strip()
    if len(payload) != 72:
        return None
    rays: List[float] = []
    try:
        for i in range(0, 72, 2):
            val = int(payload[i : i + 2], 16)
            if val >= 255:
                rays.append(3.95)
            else:
                rays.append(round((val / 254.0) * 3.95, 3))
    except ValueError:
        return None
    return rays


class RoverHub:
    def __init__(self) -> None:
        self.clients: Set[WebSocket] = set()
        self.loop: Optional[asyncio.AbstractEventLoop] = None
        self.mode: str = "sim"  # 'sim' | 'live' | 'replay'

        # Mission & Coordinate state
        self.start_xy: List[float] = [0.35, 0.35]
        self.goal_xy: List[float] = [3.15, 3.15]
        self.start_set_since_connect: bool = False

        # Auto-stop safety guardrail
        self.guard: Dict[str, Any] = {
            "enabled": True,
            "timeout_s": 90.0,
            "min_front_m": 0.14,
            "stop_on_fault": True,
            "yaw_limit_enabled": False,
            "max_yaw_deg": 35.0,
            "ref_yaw_rad": 0.0,
        }
        self.run_started_at: Optional[float] = None

        # Live serial / BT-RFCOMM state
        self.ser: Optional[Any] = None
        self.bt_sock: Optional[Any] = None
        self.bt_proc: Optional[subprocess.Popen] = None
        self.bt_write_lock = threading.Lock()
        self.serial_port: str = "BT-RFCOMM"
        self.serial_baud: int = 9600
        self.serial_connected: bool = False
        self.serial_thread: Optional[threading.Thread] = None
        self.serial_stop_evt = threading.Event()
        self.last_ack_event: Optional[asyncio.Event] = None
        self.expected_ack_prefix: Optional[str] = None
        self.seq_task: Optional[asyncio.Task] = None
        self.wd_accum: List[float] = [0.0, 0.0]
        self.live_grid: List[str] = ["U"] * (MAP_W * MAP_H)
        self.live_lo: List[int] = [0] * (MAP_W * MAP_H)
        self.host_live_grid: List[str] = ["U"] * (MAP_W * MAP_H)
        self.host_live_lo: List[int] = [0] * (MAP_W * MAP_H)
        self.stm32_readback_grid: List[str] = ["U"] * (MAP_W * MAP_H)
        self.stm32_map_kind: Optional[str] = None  # 'MB48' | 'MAP96'
        self.stm32_map_ts: Optional[str] = None
        self.knob_enabled: bool = False
        self.knob_raw: int = 0
        self.knob_permille: int = 1000
        self.last_amr_imu_samples: Optional[int] = None
        self.last_amr_wall_ts: Optional[float] = None
        self.map_parse_mode: Optional[str] = None  # 'MAP96' | 'MB48'
        self.live_view12: Optional[List[float]] = None
        self.latest_frame: Optional[Dict[str, Any]] = None
        self.auto_map_on_done: bool = True
        self.auto_map_live_poll: bool = False
        self.auto_return_on_done: bool = True
        self.pending_return_xy: Optional[List[float]] = None
        self.leg_label: str = "idle"  # 'idle' | 'outbound' | 'return'
        self.live_seen_active: bool = False
        self.last_live_telemetry_at: Optional[float] = None
        self.last_auto_map_at: float = 0.0
        self.last_bt_reconnect_at: float = 0.0
        self.bt_reconnecting: bool = False
        self.bt_auto_reconnect_port: Optional[str] = None
        self.telemetry_silence_s: float = 0.0

        # Sim engine state
        self.sim_proc: Optional[subprocess.Popen] = None
        self.sim_lock = asyncio.Lock()
        self.sim_speed: float = 1.0
        self.sim_knob_enabled = False
        self.sim_knob_raw = 4095
        self.sim_knob_permille = 1000
        self.sim_seed: int = 1
        self.sim_running: bool = False
        self.sim_maze_cache: Optional[Dict[str, Any]] = None
        self.sim_map_cache: Optional[Dict[str, Any]] = None
        self.sim_prev_wd: Optional[List[float]] = None
        self.sim_prev_t: Optional[float] = None
        self.sim_fault_latched: int = 0
        self.sim_lidar_stalled: bool = False
        self.sim_lid_scans: int = 0
        self.reference_path: List[List[float]] = []

        # Recording & Replay
        self.recording_file: Optional[Path] = None
        self.recording_handle: Optional[Any] = None
        self.recording_t0: float = 0.0
        self.replay_frames: List[Dict[str, Any]] = []
        self.replay_idx: int = 0
        self.replay_playing: bool = False
        self.replay_speed: float = 1.0
        self.replay_name: str = ""

    # ------------------- Broadcast & Recording -------------------

    async def broadcast(self, message: Dict[str, Any], record: bool = False) -> None:
        if record and self.recording_handle is not None:
            rec = {"dt": round(time.time() - self.recording_t0, 3), "event": message}
            try:
                self.recording_handle.write(json.dumps(rec, ensure_ascii=False) + "\n")
                self.recording_handle.flush()
            except OSError:
                pass

        if not self.clients:
            return
        text = json.dumps(message, ensure_ascii=False)
        stale: List[WebSocket] = []
        for ws in list(self.clients):
            try:
                await ws.send_text(text)
            except Exception:
                stale.append(ws)
        for ws in stale:
            self.clients.discard(ws)

    def start_recording(self, tag: str) -> None:
        self.stop_recording()
        stamp = time.strftime("%Y%m%d_%H%M%S")
        path = SESSIONS_DIR / f"{stamp}_{self.mode}_{tag}.jsonl"
        try:
            self.recording_handle = open(path, "w", encoding="utf-8")
            self.recording_file = path
            self.recording_t0 = time.time()
            meta = {
                "dt": 0.0,
                "event": {
                    "type": "meta",
                    "mode": self.mode,
                    "start": self.start_xy,
                    "goal": self.goal_xy,
                    "created_at": stamp,
                },
            }
            self.recording_handle.write(json.dumps(meta, ensure_ascii=False) + "\n")
            if self.mode == "sim" and self.sim_maze_cache:
                self.recording_handle.write(
                    json.dumps({"dt": 0.0, "event": self.sim_maze_cache}, ensure_ascii=False) + "\n"
                )
        except OSError:
            self.recording_handle = None

    def stop_recording(self) -> None:
        if self.recording_handle is not None:
            try:
                self.recording_handle.close()
            except OSError:
                pass
            self.recording_handle = None

    # ------------------- C Simulator Management -------------------

    async def ensure_sim_started(self) -> None:
        async with self.sim_lock:
            if self.sim_proc is not None and self.sim_proc.poll() is None:
                return
            exe = await asyncio.to_thread(ensure_sim_binary)
            proc = subprocess.Popen(
                [str(exe)],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL,
                text=True,
                bufsize=1,
                cwd=str(REPO_ROOT),
            )
            self.sim_proc = proc
            if self.sim_knob_enabled and proc.stdin is not None:
                proc.stdin.write(f"KNOB {self.sim_knob_permille}\n")
                proc.stdin.flush()
            threading.Thread(target=self._sim_stdout_worker, args=(proc,), daemon=True).start()
            for _ in range(40):
                if self.sim_maze_cache and self.sim_map_cache and self.latest_frame:
                    break
                await asyncio.sleep(0.02)

    def _sim_stdout_worker(self, proc: subprocess.Popen) -> None:
        assert proc.stdout is not None
        for raw in proc.stdout:
            line = raw.strip()
            if not line.startswith("{"):
                continue
            try:
                msg = json.loads(line)
            except json.JSONDecodeError:
                continue
            if self.loop:
                asyncio.run_coroutine_threadsafe(self._handle_sim_msg(msg), self.loop)

    async def _send_sim_cmd(self, cmd: str, expected_lines: int = 1) -> None:
        del expected_lines
        await self.ensure_sim_started()
        async with self.sim_lock:
            if not self.sim_proc or not self.sim_proc.stdin:
                return
            try:
                self.sim_proc.stdin.write(cmd.strip() + "\n")
                self.sim_proc.stdin.flush()
            except OSError:
                return

    async def _handle_sim_msg(self, msg: Dict[str, Any]) -> None:
        mtype = msg.get("type")
        if mtype == "maze":
            self.sim_maze_cache = msg
            if self.mode == "sim":
                await self.broadcast(msg, record=True)
        elif mtype == "map":
            msg["map_source"] = "sim_onboard"
            msg["stm32_rle"] = msg.get("rle", "9216U")
            msg["stm32_occ"] = msg.get("occ", 0)
            msg["stm32_kind"] = "SIM_OGM96"
            msg["stm32_ts"] = time.strftime("%H:%M:%S")
            self.sim_map_cache = msg
            if self.mode == "sim":
                await self.broadcast(msg, record=True)
        elif mtype == "ack":
            ack_text = msg.get("msg", "")
            if ack_text == "BT: GO":
                self.sim_running = True
            if ack_text.startswith("BT: START"):
                self.sim_prev_wd = None
                self.sim_prev_t = None
                self.sim_fault_latched = 0
                self.sim_lidar_stalled = False
                self.sim_lid_scans = 0
            await self.broadcast({"type": "terminal", "dir": "rx", "line": ack_text})
            if self.expected_ack_prefix and ack_text.startswith(self.expected_ack_prefix):
                if self.last_ack_event:
                    self.last_ack_event.set()
        elif mtype == "frame":
            msg["source"] = "sim"
            msg["ray_mode"] = "full72"
            step_n = int(msg.get("step", 0))
            if not self.sim_lidar_stalled and bool(msg.get("run") == 1):
                self.sim_lid_scans = 100 + (step_n // 5)
            elif self.sim_lid_scans == 0:
                self.sim_lid_scans = 100
            msg["lid_scans"] = self.sim_lid_scans
            msg["path_len"] = len(msg.get("path", []))
            msg["fs"] = self.sim_fault_latched | (0x05 if msg.get("estop") else 0)
            msg["fs_hex"] = f"0x{msg['fs']:02x}"
            msg["rst"] = "sim"
            msg["knob_raw"] = self.sim_knob_raw
            msg["knob_permille"] = self.sim_knob_permille
            msg["knob_enabled"] = self.sim_knob_enabled
            cv, cw = msg.get("cmd", [0.0, 0.0])
            scale = (self.sim_knob_permille / 1000.0) if self.sim_knob_enabled else 1.0
            if msg.get("run") == 1 and self.sim_fault_latched == 0:
                wl_t, wr_t = estimate_wheel_targets(cv, cw, scale)
            else:
                wl_t, wr_t = 0.0, 0.0
            cur_wd = msg.get("wd", [0.0, 0.0])
            cur_t = float(msg.get("t", 0.0))
            if self.sim_prev_wd is not None and self.sim_prev_t is not None and (cur_t - self.sim_prev_t) > 1e-4:
                dt_s = cur_t - self.sim_prev_t
                wl_m = (cur_wd[0] - self.sim_prev_wd[0]) / dt_s
                wr_m = (cur_wd[1] - self.sim_prev_wd[1]) / dt_s
            else:
                vel = msg.get("vel", [0.0, 0.0])
                wl_m = vel[0] - 0.080 * vel[1]
                wr_m = vel[0] + 0.080 * vel[1]
            if msg.get("run") != 1:
                wl_m, wr_m = 0.0, 0.0
            self.sim_prev_wd = [cur_wd[0], cur_wd[1]]
            self.sim_prev_t = cur_t
            msg["wheel_target"] = [round(wl_t, 3), round(wr_t, 3)]
            msg["wheel_meas"] = [round(wl_m, 3), round(wr_m, 3)]
            self.sim_running = bool(msg.get("run") == 1)
            self.latest_frame = msg
            if self.mode == "sim":
                if msg.get("state") == "RETURN" and self.leg_label != "return":
                    self.leg_label = "return"
                    self.pending_return_xy = None
                    await self.broadcast(self.status_snapshot())
                    await self.broadcast(
                        {
                            "type": "handshake",
                            "stage": "running",
                            "detail": f"去程已到站，固件已自动切入保留地图返程 (RETURN → {self.start_xy[0]:.2f}, {self.start_xy[1]:.2f})",
                        }
                    )
                if msg.get("state") == "RETURN":
                    msg["goal"] = self.start_xy
                await self.broadcast(msg, record=self.sim_running)
                await self._check_guardrail(msg)
                if not self.sim_running and self.run_started_at is not None:
                    if msg.get("state") == "DONE" and self.auto_return_on_done and self.pending_return_xy is not None:
                        ret_gx, ret_gy = self.pending_return_xy
                        cur_sx, cur_sy = self.goal_xy
                        self.pending_return_xy = None
                        self.run_started_at = None
                        self.leg_label = "return"
                        asyncio.create_task(self._auto_return_after_done(cur_sx, cur_sy, ret_gx, ret_gy))
                    elif msg.get("state") in ("DONE", "FAULT"):
                        self.pending_return_xy = None
                        self.run_started_at = None
                        self.leg_label = "idle"
                        self.stop_recording()
                        await self.broadcast(self.status_snapshot())

    async def sim_loop(self) -> None:
        await self.ensure_sim_started()
        while True:
            if self.mode == "sim" and self.sim_running:
                steps = 2 if self.sim_speed >= 2.0 else 1
                sleep_s = 0.020 / (self.sim_speed / steps)
                await self._send_sim_cmd(f"STEP {steps}", expected_lines=steps + 1)
                await asyncio.sleep(max(0.004, sleep_s))
            else:
                await asyncio.sleep(0.04)

    async def compute_reference_trajectory(self, seed: int, sx: float, sy: float, gx: float, gy: float) -> List[List[float]]:
        """Run a fast background C-Sim pass to produce a ghost reference path for Live/Sim overlay."""
        exe = await asyncio.to_thread(ensure_sim_binary)

        def _run_batch() -> List[List[float]]:
            p = subprocess.Popen(
                [str(exe)],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL,
                text=True,
                cwd=str(REPO_ROOT),
            )
            assert p.stdin is not None and p.stdout is not None
            cmds = [f"INIT {seed} {sx:.2f} {sy:.2f} {gx:.2f} {gy:.2f} 0", "GO"]
            for _ in range(25):
                cmds.append("STEP 120")
            cmds.append("QUIT")
            out, _ = p.communicate("\n".join(cmds) + "\n", timeout=4.0)
            pts: List[List[float]] = []
            for ln in out.splitlines():
                if not ln.startswith('{"type":"frame"'):
                    continue
                try:
                    fr = json.loads(ln)
                except json.JSONDecodeError:
                    continue
                tp = fr.get("true_pose") or fr.get("pose")
                if tp:
                    if not pts or math.hypot(tp[0] - pts[-1][0], tp[1] - pts[-1][1]) >= 0.04:
                        pts.append([round(tp[0], 3), round(tp[1], 3)])
                if fr.get("state") in ("DONE", "FAULT"):
                    break
            return pts

        self.reference_path = await asyncio.to_thread(_run_batch)
        await self.broadcast({"type": "reference_path", "points": self.reference_path})
        return self.reference_path

    # ------------------- Live Serial / BT-RFCOMM Management -------------------

    def list_serial_ports(self) -> List[Dict[str, str]]:
        result: List[Dict[str, str]] = []
        if os.name == "nt":
            result.append({"port": "BT-RFCOMM", "desc": "HC-04 蓝牙直连 (04:26:03:17:05:6E · 推荐)"})
        bt_out: List[Dict[str, str]] = []
        normal_ports: List[Dict[str, str]] = []
        bt_in: List[Dict[str, str]] = []
        if list_ports is not None:
            for p in list_ports.comports():
                hwid = (getattr(p, "hwid", "") or "").upper()
                desc = p.description or p.device
                if _is_bt_incoming_port(p):
                    bt_in.append({"port": p.device, "desc": f"{desc} [Windows 蓝牙入站死口 · 勿选]"})
                elif "BTHENUM" in hwid and "04260317056E" in hwid:
                    bt_out.append({"port": p.device, "desc": f"{desc} [HC-04 蓝牙出站串口 · 备用]"})
                else:
                    normal_ports.append({"port": p.device, "desc": desc})
        result.extend(bt_out)
        result.append({"port": "MOCK-ROVER", "desc": "虚拟实车回放 (离线测试 1Hz 平滑/拉图/看门狗)"})
        result.extend(normal_ports)
        result.extend(bt_in)
        return result

    async def connect_serial(self, port: str, baud: int) -> Dict[str, Any]:
        await self.disconnect_serial()

        if port.upper() == "MOCK-ROVER":
            mock_py = Path(__file__).resolve().parent / "mock_rover.py"

            def _open_mock() -> subprocess.Popen:
                proc = subprocess.Popen(
                    [sys.executable, str(mock_py)],
                    stdin=subprocess.PIPE,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                    bufsize=1,
                )
                ready = proc.stdout.readline().strip() if proc.stdout else ""
                if ready != "MOCK_ROVER_READY":
                    raise RuntimeError(ready or "Mock rover failed to start")
                return proc

            try:
                self.bt_proc = await asyncio.wait_for(asyncio.to_thread(_open_mock), timeout=5.0)
            except Exception as exc:
                self.bt_proc = None
                return {"ok": False, "error": f"启动虚拟小车失败: {exc}"}

            self.serial_port = "MOCK-ROVER"
            self.serial_baud = baud
            self.serial_connected = True
            self.start_set_since_connect = False
            self.last_live_telemetry_at = time.time()
            self.telemetry_silence_s = 0.0
            self.wd_accum = [0.0, 0.0]
            self.live_grid = ["U"] * (MAP_W * MAP_H)
            self.live_lo = [0] * (MAP_W * MAP_H)
            self.host_live_grid = ["U"] * (MAP_W * MAP_H)
            self.host_live_lo = [0] * (MAP_W * MAP_H)
            self.stm32_readback_grid = ["U"] * (MAP_W * MAP_H)
            self.stm32_map_kind = None
            self.stm32_map_ts = None
            self.last_amr_imu_samples = None
            self.last_amr_wall_ts = None
            self.serial_stop_evt.clear()
            self.serial_thread = threading.Thread(target=self._bt_reader_worker, daemon=True)
            self.serial_thread.start()
            await self.broadcast(self.status_snapshot())
            return {"ok": True, "port": self.serial_port, "baud": baud}

        incoming_ports = (
            {p.device.upper() for p in list_ports.comports() if _is_bt_incoming_port(p)}
            if list_ports is not None
            else set()
        )
        redirected_from = port if port.upper() in incoming_ports else None
        existing_com = {p.device.upper() for p in list_ports.comports()} if list_ports is not None else set()
        use_bt_bridge = (
            os.name == "nt"
            and (
                port.upper().startswith("BT")
                or redirected_from is not None
                or (port.upper() == "COM7" and "COM7" not in existing_com)
            )
        )

        if use_bt_bridge:
            addr = "04260317056E"
            if ":" in port:
                cand = port.split(":", 1)[1].replace(":", "").strip()
                if len(cand) == 12:
                    addr = cand

            if redirected_from:
                await self.broadcast(
                    {
                        "type": "terminal",
                        "dir": "tx",
                        "line": f"[BT-AUTO] 检测到 {redirected_from} 为 Windows 蓝牙入站端口（无数据通路），已自动改用 HC-04 蓝牙直连 ({addr})",
                    }
                )

            mac_colon = _format_bt_mac(addr)
            rfcomm_err: Optional[str] = None
            if hasattr(socket, "AF_BLUETOOTH") and hasattr(socket, "BTPROTO_RFCOMM"):
                def _open_rfcomm_sock() -> socket.socket:
                    sock = socket.socket(socket.AF_BLUETOOTH, socket.SOCK_STREAM, socket.BTPROTO_RFCOMM)
                    sock.settimeout(6.0)
                    try:
                        sock.connect((mac_colon, 1))
                    except Exception:
                        sock.close()
                        raise
                    sock.settimeout(0.25)
                    return sock

                try:
                    self.bt_sock = await asyncio.wait_for(asyncio.to_thread(_open_rfcomm_sock), timeout=7.0)
                except Exception as exc:
                    self.bt_sock = None
                    rfcomm_err = str(exc)

            if self.bt_sock is not None:
                self.serial_port = f"BT:{addr}"
                self.bt_auto_reconnect_port = self.serial_port
                self.serial_baud = baud
                self.serial_connected = True
                self.start_set_since_connect = False
                self.last_live_telemetry_at = time.time()
                self.telemetry_silence_s = 0.0
                self.wd_accum = [0.0, 0.0]
                self.live_grid = ["U"] * (MAP_W * MAP_H)
                self.live_lo = [0] * (MAP_W * MAP_H)
                self.host_live_grid = ["U"] * (MAP_W * MAP_H)
                self.host_live_lo = [0] * (MAP_W * MAP_H)
                self.stm32_readback_grid = ["U"] * (MAP_W * MAP_H)
                self.stm32_map_kind = None
                self.stm32_map_ts = None
                self.last_amr_imu_samples = None
                self.last_amr_wall_ts = None
                self.serial_stop_evt.clear()
                self.serial_thread = threading.Thread(target=self._bt_sock_reader_worker, daemon=True)
                self.serial_thread.start()
                await self.broadcast(self.status_snapshot())
                return {"ok": True, "port": self.serial_port, "baud": baud}

            # Fallback 1: dedicated HC-04 Outgoing COM port (e.g., COM8) if present
            out_com = _find_bt_outgoing_com(addr)
            if out_com and serial is not None:
                try:
                    def _open_out_com() -> Any:
                        s = serial.Serial()
                        s.port = out_com
                        s.baudrate = baud
                        s.dtr = False
                        s.rts = False
                        s.timeout = 0.08
                        s.write_timeout = 0.6
                        s.open()
                        return s

                    self.ser = await asyncio.wait_for(asyncio.to_thread(_open_out_com), timeout=6.0)
                    self.serial_port = out_com
                    self.bt_auto_reconnect_port = f"BT:{addr}"
                    self.serial_baud = baud
                    self.serial_connected = True
                    self.start_set_since_connect = False
                    self.last_live_telemetry_at = time.time()
                    self.telemetry_silence_s = 0.0
                    self.wd_accum = [0.0, 0.0]
                    self.live_grid = ["U"] * (MAP_W * MAP_H)
                    self.live_lo = [0] * (MAP_W * MAP_H)
                    self.serial_stop_evt.clear()
                    self.serial_thread = threading.Thread(target=self._serial_reader_worker, daemon=True)
                    self.serial_thread.start()
                    await self.broadcast(
                        {"type": "terminal", "dir": "tx", "line": f"[BT-AUTO] 原生 RFCOMM 未通，已回退连接出站串口 {out_com}@{baud}"}
                    )
                    await self.broadcast(self.status_snapshot())
                    return {"ok": True, "port": out_com, "baud": baud}
                except Exception as com_exc:
                    self.ser = None
                    rfcomm_err = f"RFCOMM={rfcomm_err or 'unavailable'}; {out_com}={com_exc}"

            return {
                "ok": False,
                "error": f"蓝牙连接 ({mac_colon}) 失败: {rfcomm_err or '模块未响应'}。请确认①小车电池已开且 JP5=E5V、②HC-04 指示灯正在快闪（未被手机或其它电脑占用）。",
            }

        if serial is None:
            return {"ok": False, "error": "pyserial 未安装"}

        def _open() -> Any:
            s = serial.Serial()
            s.port = port
            s.baudrate = baud
            s.dtr = False
            s.rts = False
            s.timeout = 0.08
            s.write_timeout = 0.6
            s.open()
            return s

        try:
            self.ser = await asyncio.wait_for(asyncio.to_thread(_open), timeout=6.0)
        except Exception as exc:
            self.ser = None
            return {"ok": False, "error": f"打开 {port}@{baud} 失败: {exc}"}

        self.serial_port = port
        self.serial_baud = baud
        self.serial_connected = True
        self.start_set_since_connect = False
        self.last_live_telemetry_at = time.time()
        self.telemetry_silence_s = 0.0
        self.wd_accum = [0.0, 0.0]
        self.live_grid = ["U"] * (MAP_W * MAP_H)
        self.live_lo = [0] * (MAP_W * MAP_H)
        self.serial_stop_evt.clear()
        self.serial_thread = threading.Thread(target=self._serial_reader_worker, daemon=True)
        self.serial_thread.start()
        await self.broadcast(self.status_snapshot())
        return {"ok": True, "port": port, "baud": baud}

    async def disconnect_serial(self, manual: bool = False) -> None:
        if manual:
            self.bt_auto_reconnect_port = None
        self.serial_stop_evt.set()
        self.pending_return_xy = None
        self.run_started_at = None
        self.live_seen_active = False
        self.leg_label = "idle"
        if self.bt_proc is not None:
            try:
                if self.bt_proc.stdin:
                    self.bt_proc.stdin.close()
            except Exception:
                pass
            try:
                self.bt_proc.terminate()
                self.bt_proc.wait(timeout=2.0)
            except Exception:
                try:
                    self.bt_proc.kill()
                except Exception:
                    pass
            self.bt_proc = None
        if self.bt_sock is not None:
            try:
                self.bt_sock.close()
            except Exception:
                pass
            self.bt_sock = None
        if self.ser is not None:
            try:
                self.ser.close()
            except Exception:
                pass
            self.ser = None
        self.serial_connected = False
        await self.broadcast(self.status_snapshot())

    def _write_serial_raw(self, cmd: str) -> bool:
        if not self.serial_connected:
            return False
        if self.bt_proc is not None and self.bt_proc.stdin is not None:
            try:
                with self.bt_write_lock:
                    self.bt_proc.stdin.write(cmd.strip() + "\n")
                    self.bt_proc.stdin.flush()
                return True
            except Exception:
                return False
        if self.bt_sock is not None:
            try:
                with self.bt_write_lock:
                    self.bt_sock.sendall((cmd.strip() + "\r\n").encode("ascii", errors="ignore"))
                return True
            except Exception:
                return False
        if not self.ser:
            return False
        try:
            self.ser.write((cmd.strip() + "\n").encode("ascii", errors="ignore"))
            self.ser.flush()
            return True
        except Exception:
            return False

    def _bt_reader_worker(self) -> None:
        proc = self.bt_proc
        while not self.serial_stop_evt.is_set() and proc is not None and proc.stdout is not None:
            try:
                line = proc.stdout.readline()
            except Exception:
                break
            if not line:
                break
            clean = line.strip("\r\n")
            if not clean.strip():
                continue
            if self.loop:
                asyncio.run_coroutine_threadsafe(self._on_serial_line(clean), self.loop)
        self.serial_connected = False
        if self.loop:
            asyncio.run_coroutine_threadsafe(self.broadcast(self.status_snapshot()), self.loop)

    def _bt_sock_reader_worker(self) -> None:
        buf = ""
        sock = self.bt_sock
        while not self.serial_stop_evt.is_set() and sock is not None:
            try:
                chunk = sock.recv(1024)
            except TimeoutError:
                continue
            except OSError:
                break
            except Exception:
                break
            if not chunk:
                break
            buf += chunk.decode("ascii", errors="replace")
            while "\n" in buf:
                line, buf = buf.split("\n", 1)
                clean = line.strip("\r\n")
                if not clean.strip():
                    continue
                if self.loop:
                    asyncio.run_coroutine_threadsafe(self._on_serial_line(clean), self.loop)
        self.serial_connected = False
        if self.loop:
            asyncio.run_coroutine_threadsafe(self.broadcast(self.status_snapshot()), self.loop)

    def _serial_reader_worker(self) -> None:
        buf = ""
        while not self.serial_stop_evt.is_set() and self.ser is not None:
            try:
                chunk = self.ser.read(1024)
            except Exception:
                break
            if not chunk:
                continue
            buf += chunk.decode("ascii", errors="replace")
            while "\n" in buf:
                line, buf = buf.split("\n", 1)
                clean = line.strip("\r\n")
                if not clean.strip():
                    continue
                if self.loop:
                    asyncio.run_coroutine_threadsafe(self._on_serial_line(clean), self.loop)
        self.serial_connected = False
        if self.loop:
            asyncio.run_coroutine_threadsafe(self.broadcast(self.status_snapshot()), self.loop)

    async def _on_serial_line(self, line: str) -> None:
        stripped = line.strip()

        # 1) High-rate 36-beam compressed LiDAR frame `L <72 hex>`
        l_rays = parse_l_frame(stripped)
        if l_rays is not None:
            evt = {"type": "lidar36", "rays": l_rays, "raw": stripped, "ts": time.strftime("%H:%M:%S")}
            if self.mode == "live":
                await self.broadcast(evt, record=True)
                if self.latest_frame and "pose" in self.latest_frame:
                    self._integrate_live_rays(self.latest_frame["pose"], l_rays)
                    await self._emit_live_map(map_source="host_l36")
            return

        # 2) Map headers & progressive rows (`MAP 96 96 ...` or `MB 48 ...`)
        if stripped.startswith("MAP "):
            self.map_parse_mode = "MAP96"
            self.stm32_readback_grid = ["U"] * (MAP_W * MAP_H)
            self.stm32_map_kind = "MAP96"
            await self.broadcast({"type": "terminal", "dir": "rx", "line": stripped})
            return
        if stripped.startswith("MB "):
            self.map_parse_mode = "MB48"
            self.stm32_readback_grid = ["U"] * (MAP_W * MAP_H)
            self.stm32_map_kind = "MB48"
            await self.broadcast({"type": "terminal", "dir": "rx", "line": stripped})
            return

        m_row = HEX_ROW_RE.match(line)
        if m_row and self.map_parse_mode in ("MAP96", "MB48"):
            row_idx = int(m_row.group(1), 16)
            chars = m_row.group(2)
            if self.map_parse_mode == "MAP96" and row_idx < MAP_H:
                for x, ch in enumerate(chars[:MAP_W]):
                    cell_v = "O" if ch == "#" else ("F" if ch == "." else "U")
                    self.stm32_readback_grid[row_idx * MAP_W + x] = cell_v
                    self.live_grid[row_idx * MAP_W + x] = cell_v
                if row_idx % 8 == 7 or row_idx == MAP_H - 1:
                    self.stm32_map_ts = time.strftime("%H:%M:%S")
                    await self._emit_live_map(map_source="stm32_map96")
                if row_idx >= MAP_H - 1:
                    self.map_parse_mode = None
                return
            if self.map_parse_mode == "MB48" and row_idx < 48:
                for x, ch in enumerate(chars[:48]):
                    val = "O" if ch == "#" else None
                    for dy in range(2):
                        for dx in range(2):
                            idx = (row_idx * 2 + dy) * MAP_W + (x * 2 + dx)
                            if val == "O":
                                self.stm32_readback_grid[idx] = "O"
                                self.live_grid[idx] = "O"
                            else:
                                self.stm32_readback_grid[idx] = "U"
                                if self.live_grid[idx] == "O":
                                    self.live_grid[idx] = "U"
                if row_idx % 6 == 0:
                    self.stm32_map_ts = time.strftime("%H:%M:%S")
                    await self._emit_live_map(map_source="stm32_mb48")
                if row_idx == 0:
                    self.map_parse_mode = None
                return

        await self.broadcast({"type": "terminal", "dir": "rx", "line": stripped})

        # 2.4) Submission FreeRTOS + ICP diagnostic response `RTOS heap=...`
        if stripped.startswith("RTOS "):
            await self.broadcast(
                {
                    "type": "rtos_info",
                    "raw": stripped,
                    "ts": time.strftime("%H:%M:%S"),
                },
                record=True,
            )
            return

        # 2.5) Immediate FAULT transition line `FAULT fs=0x.. was=0x.. es=..`
        if stripped.startswith("FAULT "):
            f_kv: Dict[str, str] = {}
            for tok in stripped.split()[1:]:
                if "=" in tok:
                    fk, fv = tok.split("=", 1)
                    f_kv[fk] = fv
            try:
                f_val = int(f_kv.get("fs", "0x00"), 16)
            except ValueError:
                f_val = 0
            await self.broadcast(
                {
                    "type": "fault_event",
                    "fs": f_val,
                    "fs_hex": f"0x{f_val:02x}",
                    "was_hex": f_kv.get("was", "0x00"),
                    "es_src": f_kv.get("es", "none"),
                    "ts": time.strftime("%H:%M:%S"),
                },
                record=True,
            )
            return

        # 3) Command echo ACKs (`BT: START`, `BT: GOAL`, `BT: GO`, `BT: STOP`, `BT: KNOB`)
        if stripped.startswith("BT:"):
            if stripped.startswith("BT: KNOB "):
                # Format: `BT: KNOB on raw=2048 permille=500`
                parts = stripped.split()
                if len(parts) >= 3:
                    self.knob_enabled = parts[2].lower() == "on"
                for tok in parts[3:]:
                    if tok.startswith("raw="):
                        try:
                            self.knob_raw = int(tok.split("=", 1)[1])
                        except ValueError:
                            pass
                    elif tok.startswith("permille="):
                        try:
                            self.knob_permille = int(tok.split("=", 1)[1])
                        except ValueError:
                            pass
                await self.broadcast(
                    {
                        "type": "knob_state",
                        "enabled": self.knob_enabled,
                        "raw": self.knob_raw,
                        "permille": self.knob_permille,
                    },
                    record=True,
                )
            if stripped.startswith("BT: START"):
                self.start_set_since_connect = True
                self.wd_accum = [0.0, 0.0]
                self.live_grid = ["U"] * (MAP_W * MAP_H)
                self.live_lo = [0] * (MAP_W * MAP_H)
                self.host_live_grid = ["U"] * (MAP_W * MAP_H)
                self.host_live_lo = [0] * (MAP_W * MAP_H)
                self.stm32_readback_grid = ["U"] * (MAP_W * MAP_H)
                self.stm32_map_kind = None
                self.stm32_map_ts = None
                self.last_amr_imu_samples = None
                self.last_amr_wall_ts = None
                await self._emit_live_map(map_source="host_l36")
            if self.expected_ack_prefix and stripped.startswith(self.expected_ack_prefix):
                if self.last_ack_event:
                    self.last_ack_event.set()
            return

        # 4) Stationary 12-sector probe `VIEW2 <12 floats>`
        if stripped.startswith("VIEW2 "):
            try:
                sects = [float(x) for x in stripped.split()[1:13]]
                if len(sects) == 12:
                    self.live_view12 = sects
                    await self.broadcast({"type": "view12", "sectors": sects}, record=True)
            except ValueError:
                pass
            return

        # 5) Main 1 Hz `AMR st=...` telemetry line
        amr = parse_amr_line(stripped)
        if amr is not None:
            now_wall = time.time()
            self.last_live_telemetry_at = now_wall
            if self.telemetry_silence_s > 0.0:
                self.telemetry_silence_s = 0.0
                await self.broadcast({"type": "telemetry_silence", "silence_s": 0.0})
            self.knob_raw = amr["knob_raw"]
            self.knob_permille = amr["knob_permille"]
            if amr["knob_enabled"] is not None:
                self.knob_enabled = amr["knob_enabled"]
            # Authoritative STM32 time step from 100 Hz IMU counter (immune to BT burst jitter)
            dt_hw = 1.0
            if self.last_amr_imu_samples is not None:
                d_imu = amr["imu_samples"] - self.last_amr_imu_samples
                if 30 <= d_imu <= 300:
                    dt_hw = d_imu * 0.010
                elif self.last_amr_wall_ts is not None:
                    dt_hw = max(0.4, min(2.5, now_wall - self.last_amr_wall_ts))
            elif self.last_amr_wall_ts is not None:
                dt_hw = max(0.4, min(2.5, now_wall - self.last_amr_wall_ts))
            self.last_amr_imu_samples = amr["imu_samples"]
            self.last_amr_wall_ts = now_wall

            wl_meas = round(amr["wd_delta"][0] / dt_hw, 3)
            wr_meas = round(amr["wd_delta"][1] / dt_hw, 3)
            cv, cw = amr["cmd"]
            scale = (self.knob_permille / 1000.0) if self.knob_enabled else 1.0
            if amr["run"] == 1 and amr["fs"] == 0 and amr["estop"] == 0:
                if amr["knob_enabled"] is None:
                    # Archived firmware clipped each wheel at the reduced cap.
                    cap = 0.74 * scale
                    wl_tgt = round(max(-cap, min(cap, cv - 0.080 * cw)), 3)
                    wr_tgt = round(max(-cap, min(cap, cv + 0.080 * cw)), 3)
                else:
                    wl_tgt, wr_tgt = estimate_wheel_targets(cv, cw, scale)
            else:
                wl_tgt, wr_tgt = 0.0, 0.0

            self.wd_accum[0] = round(self.wd_accum[0] + amr["wd_delta"][0], 3)
            self.wd_accum[1] = round(self.wd_accum[1] + amr["wd_delta"][1], 3)
            frame = {
                "type": "frame",
                "source": "live",
                "t": round(now_wall - self.run_started_at, 2) if self.run_started_at else 0.0,
                "state": amr["state"],
                "run": amr["run"],
                "pose": amr["pose"],
                "goal": self.start_xy if amr["state"] == "RETURN" else self.goal_xy,
                "start": self.start_xy,
                "cmd": amr["cmd"],
                "wheel_target": [wl_tgt, wr_tgt],
                "wheel_meas": [wl_meas, wr_meas],
                "front": amr["front"],
                "left": amr["left"],
                "right": amr["right"],
                "gz": amr["gz"],
                "gpk": amr["gpk"],
                "wd": list(self.wd_accum),
                "wd_delta": amr["wd_delta"],
                "hz": amr["hz"],
                "iz_ms": amr["iz_ms"],
                "oz_ms": amr["oz_ms"],
                "map_occ": amr["map_occ"],
                "icp": amr["icp"],
                "icp_accepted": amr["icp_accepted"],
                "icp_attempts": amr["icp_attempts"],
                "rtos_heap": amr["rtos_heap"],
                "path_len": amr["path_len"],
                "gd": amr["gd"],
                "scan_pts": amr["scan_pts"],
                "lid_scans": amr["lid_scans"],
                "lid_bytes": amr["lid_bytes"],
                "imu_samples": amr["imu_samples"],
                "imu_errors": amr["imu_errors"],
                "fs": amr["fs"],
                "fs_hex": amr["fs_hex"],
                "knob_raw": amr["knob_raw"],
                "knob_permille": amr["knob_permille"],
                "knob_enabled": self.knob_enabled,
                "estop": amr["estop"],
                "lidar_cut": amr["lidar_cut"],
                "bench_duty": amr["bench_duty"],
                "rst": amr["rst"],
                "exit_time_s": amr["exit_time_s"],
                "return_time_s": amr["return_time_s"],
                "ray_mode": "sectors3",
            }
            self.latest_frame = frame
            if self.mode == "live":
                await self.broadcast(frame, record=bool(self.run_started_at is not None or amr["run"] == 1))
                await self._check_guardrail(frame)
                if self.run_started_at is not None:
                    if amr["state"] == "RETURN" and self.leg_label != "return":
                        self.leg_label = "return"
                        self.pending_return_xy = None
                        self.live_seen_active = True
                        await self.broadcast(self.status_snapshot())
                        await self.broadcast(
                            {
                                "type": "handshake",
                                "stage": "running",
                                "detail": f"去程已到站，小车已自动切入保留地图返程 (RETURN → {self.start_xy[0]:.2f}, {self.start_xy[1]:.2f})",
                            }
                        )
                    if amr["run"] == 1 and amr["state"] not in ("DONE", "FAULT"):
                        self.live_seen_active = True
                    settled_done = self.live_seen_active or (time.time() - self.run_started_at) > 2.5
                    if amr["state"] == "DONE" and settled_done:
                        if self.auto_return_on_done and self.pending_return_xy is not None:
                            ret_gx, ret_gy = self.pending_return_xy
                            cur_sx, cur_sy = self.goal_xy
                            self.pending_return_xy = None
                            self.run_started_at = None
                            self.live_seen_active = False
                            self.leg_label = "return"
                            asyncio.create_task(
                                self._auto_return_after_done(cur_sx, cur_sy, ret_gx, ret_gy)
                            )
                        else:
                            self.pending_return_xy = None
                            self.run_started_at = None
                            self.live_seen_active = False
                            self.leg_label = "idle"
                            if amr["run"] == 1:
                                self._write_serial_raw("X")
                            self.stop_recording()
                            await self.broadcast(self.status_snapshot())
                            if self.auto_map_on_done and self.map_parse_mode is None:
                                asyncio.create_task(self._auto_fetch_map_after_done())
                    elif amr["state"] == "FAULT" and settled_done:
                        self.pending_return_xy = None
                        self.run_started_at = None
                        self.live_seen_active = False
                        self.leg_label = "idle"
                        self.stop_recording()
                        await self.broadcast(self.status_snapshot())

    async def _auto_return_after_done(self, sx: float, sy: float, gx: float, gy: float) -> None:
        await self.broadcast(
            {
                "type": "handshake",
                "stage": "waiting",
                "step": 1,
                "total": 2,
                "cmd": f"E {gx:.2f} {gy:.2f}",
                "detail": f"去程已到站 (DONE)！0.5s 后自动保留地图返程 → ({gx:.2f}, {gy:.2f})",
            }
        )
        await self.broadcast(self.status_snapshot())
        await asyncio.sleep(0.5)
        if self.mode == "live" and not self.serial_connected:
            self.leg_label = "idle"
            self.stop_recording()
            await self.broadcast(self.status_snapshot())
            return
        await self.dispatch_mission(
            sx, sy, gx, gy, retain_map=True, auto_return=False, keep_recording=True
        )

    async def _auto_fetch_map_after_done(self) -> None:
        await asyncio.sleep(0.6)
        if self.mode == "live" and self.serial_connected and self.map_parse_mode is None:
            cmd = "D" if self.serial_baud >= 115200 else "B"
            self.last_auto_map_at = time.time()
            await self.broadcast({"type": "terminal", "dir": "tx", "line": f"{cmd} (到站自动拉图)"})
            self._write_serial_raw(cmd)

    async def _reconnect_bt_preserve_state(self) -> None:
        if self.bt_reconnecting:
            return
        self.bt_reconnecting = True
        self.last_bt_reconnect_at = time.time()
        saved_port = self.serial_port
        saved_baud = self.serial_baud
        saved_run_started = self.run_started_at
        saved_leg = self.leg_label
        saved_pending_ret = self.pending_return_xy
        saved_live_active = self.live_seen_active
        saved_start_set = self.start_set_since_connect
        saved_grid = list(self.live_grid)
        saved_lo = list(self.live_lo)
        saved_host_grid = list(self.host_live_grid)
        saved_host_lo = list(self.host_live_lo)
        saved_stm32_grid = list(self.stm32_readback_grid)
        saved_stm32_kind = self.stm32_map_kind
        saved_stm32_ts = self.stm32_map_ts
        saved_wd = list(self.wd_accum)
        try:
            await self.broadcast(
                {"type": "terminal", "dir": "tx", "line": f"[BT-AUTO] 遥测静默 {self.telemetry_silence_s:.1f}s，正在自动重连 {saved_port}..."}
            )
            res = await self.connect_serial(saved_port, saved_baud)
            self.run_started_at = saved_run_started
            self.leg_label = saved_leg
            self.pending_return_xy = saved_pending_ret
            self.live_seen_active = saved_live_active
            self.start_set_since_connect = saved_start_set
            self.live_grid = saved_grid
            self.live_lo = saved_lo
            self.host_live_grid = saved_host_grid
            self.host_live_lo = saved_host_lo
            self.stm32_readback_grid = saved_stm32_grid
            self.stm32_map_kind = saved_stm32_kind
            self.stm32_map_ts = saved_stm32_ts
            self.wd_accum = saved_wd
            if res.get("ok"):
                await self.broadcast(
                    {"type": "terminal", "dir": "rx", "line": f"[BT-AUTO] 自动重连成功 ({res.get('port')})，继续接收遥测"}
                )
            else:
                await self.broadcast(
                    {"type": "terminal", "dir": "rx", "line": f"[BT-AUTO] 重连暂未成功: {res.get('error')}"}
                )
            await self.broadcast(self.status_snapshot())
        finally:
            self.bt_reconnecting = False

    async def live_monitor_loop(self) -> None:
        """Passive telemetry silence indicator + persistent BT-RFCOMM auto-reconnect."""
        while True:
            await asyncio.sleep(1.0)
            if self.mode != "live":
                continue
            now = time.time()
            if not self.serial_connected:
                if (
                    self.bt_auto_reconnect_port
                    and not self.bt_reconnecting
                    and (now - self.last_bt_reconnect_at) >= 5.0
                ):
                    self.serial_port = self.bt_auto_reconnect_port
                    asyncio.create_task(self._reconnect_bt_preserve_state())
                continue
            if self.last_live_telemetry_at is not None:
                silence = max(0.0, now - self.last_live_telemetry_at)
                if silence >= 3.0:
                    self.telemetry_silence_s = round(silence, 1)
                    await self.broadcast({"type": "telemetry_silence", "silence_s": self.telemetry_silence_s})
                if (
                    silence >= 8.0
                    and self.serial_port.startswith("BT:")
                    and not self.bt_reconnecting
                    and (now - self.last_bt_reconnect_at) >= 12.0
                ):
                    asyncio.create_task(self._reconnect_bt_preserve_state())
            if (
                self.auto_map_live_poll
                and self.run_started_at is not None
                and self.map_parse_mode is None
                and (now - self.last_auto_map_at) >= 10.0
            ):
                self.last_auto_map_at = now
                await self.broadcast({"type": "terminal", "dir": "tx", "line": "B (周期自动刷墙)"})
                self._write_serial_raw("B")

    def _integrate_live_rays(self, pose: List[float], rays: List[float]) -> None:
        px, py, pth = pose[0], pose[1], pose[2]
        n = len(rays)
        if n <= 0:
            return
        for i, r in enumerate(rays):
            if r < 0.10 or r > 3.94:
                continue
            ang = pth + (i * math.tau) / n
            ca = math.cos(ang)
            sa = math.sin(ang)
            hit = r < 3.85
            free_end = min(r - 0.04, 3.80)
            t = 0.0
            while t < free_end:
                cx = int(math.floor((px + ca * t - MAP_OX) / MAP_RES))
                cy = int(math.floor((py + sa * t - MAP_OY) / MAP_RES))
                if 0 <= cx < MAP_W and 0 <= cy < MAP_H:
                    idx = cy * MAP_W + cx
                    v = max(-40, self.live_lo[idx] - 2)
                    self.live_lo[idx] = v
                    self.live_grid[idx] = "O" if v > 8 else ("F" if v < -3 else "U")
                    hv = max(-40, self.host_live_lo[idx] - 2)
                    self.host_live_lo[idx] = hv
                    self.host_live_grid[idx] = "O" if hv > 8 else ("F" if hv < -3 else "U")
                t += 0.045
            if hit:
                cx = int(math.floor((px + ca * r - MAP_OX) / MAP_RES))
                cy = int(math.floor((py + sa * r - MAP_OY) / MAP_RES))
                if 0 <= cx < MAP_W and 0 <= cy < MAP_H:
                    idx = cy * MAP_W + cx
                    v = min(60, self.live_lo[idx] + 12)
                    self.live_lo[idx] = v
                    self.live_grid[idx] = "O" if v > 8 else ("F" if v < -3 else "U")
                    hv = min(60, self.host_live_lo[idx] + 12)
                    self.host_live_lo[idx] = hv
                    self.host_live_grid[idx] = "O" if hv > 8 else ("F" if hv < -3 else "U")

    async def _emit_live_map(self, map_source: str = "host_l36") -> None:
        occ = sum(1 for c in self.live_grid if c == "O")
        host_occ = sum(1 for c in self.host_live_grid if c == "O")
        stm32_occ = sum(1 for c in self.stm32_readback_grid if c == "O")
        msg = {
            "type": "map",
            "w": MAP_W,
            "h": MAP_H,
            "ox": MAP_OX,
            "oy": MAP_OY,
            "res": MAP_RES,
            "occ": occ,
            "rle": encode_grid_rle(self.live_grid),
            "map_source": map_source,
            "host_occ": host_occ,
            "host_rle": encode_grid_rle(self.host_live_grid),
            "stm32_occ": stm32_occ,
            "stm32_rle": encode_grid_rle(self.stm32_readback_grid),
            "stm32_kind": self.stm32_map_kind,
            "stm32_ts": self.stm32_map_ts,
        }
        await self.broadcast(msg, record=True)

    # ------------------- Echo-Verified Command Sequencer -------------------

    async def send_command_wait_ack(self, cmd: str, ack_prefix: str, timeout: float = 5.0) -> bool:
        self.expected_ack_prefix = ack_prefix
        self.last_ack_event = asyncio.Event()
        await self.broadcast({"type": "terminal", "dir": "tx", "line": cmd})

        if self.mode == "sim":
            if cmd.startswith("S "):
                parts = cmd.split()
                deg = parts[3] if len(parts) >= 4 else "0"
                await self._send_sim_cmd(f"START {parts[1]} {parts[2]} {deg}", expected_lines=4)
            elif cmd.startswith("E "):
                parts = cmd.split()
                await self._send_sim_cmd(f"GOAL {parts[1]} {parts[2]}", expected_lines=3)
            elif cmd == "G":
                await self._send_sim_cmd("GO", expected_lines=1)
            elif cmd == "X":
                await self._send_sim_cmd("STOP", expected_lines=2)
        elif self.mode == "live":
            if not self._write_serial_raw(cmd):
                self.expected_ack_prefix = None
                return False
        else:
            return False

        try:
            await asyncio.wait_for(self.last_ack_event.wait(), timeout=timeout)
            return True
        except asyncio.TimeoutError:
            return False
        finally:
            self.expected_ack_prefix = None

    async def emergency_stop(self, reason: str = "手动触发急停 (X)") -> None:
        if self.seq_task and not self.seq_task.done():
            self.seq_task.cancel()
        self.pending_return_xy = None
        self.run_started_at = None
        self.live_seen_active = False
        self.leg_label = "idle"
        if self.mode == "sim":
            self.sim_running = False
            await self._send_sim_cmd("STOP", expected_lines=2)
        elif self.mode == "live":
            self._write_serial_raw("X")
        self.stop_recording()
        await self.broadcast(
            {
                "type": "guard_alert",
                "reason": reason,
                "ts": time.strftime("%H:%M:%S"),
            }
        )
        await self.broadcast({"type": "handshake", "stage": "stopped", "detail": reason})

    async def set_lidar_demo(self, cut: bool) -> None:
        if self.mode not in ("live", "sim"):
            return
        if cut:
            if self.seq_task and not self.seq_task.done():
                self.seq_task.cancel()
            self.pending_return_xy = None
        cmd = "!" if cut else "J"
        if self.mode == "live":
            if not self._write_serial_raw(cmd):
                await self.broadcast({"type": "guard_alert", "reason": "蓝牙命令发送失败，请检查连接", "ts": time.strftime("%H:%M:%S")})
                return
        else:
            await self._send_sim_cmd("LIDAR_CUT" if cut else "LIDAR_RESTORE")
        await self.broadcast({"type": "terminal", "dir": "tx", "line": cmd}, record=True)

    async def _check_guardrail(self, frame: Dict[str, Any]) -> None:
        if not self.guard.get("enabled") or frame.get("run") != 1:
            return
        now = time.time()
        if self.run_started_at and (now - self.run_started_at) > float(self.guard["timeout_s"]):
            await self.emergency_stop(f"安全护栏触发：单程超时 > {self.guard['timeout_s']:.0f}s")
            return
        if self.guard.get("stop_on_fault") and int(frame.get("fs", 0)) != 0:
            await self.emergency_stop(f"安全护栏触发：故障标志位 fs={frame.get('fs_hex')}")
            return
        front = float(frame.get("front", 9.9))
        min_front = float(self.guard.get("min_front_m", 0.14))
        if 0.01 < front < min_front and frame.get("cmd", [0.0, 0.0])[0] > 0.02:
            await self.emergency_stop(f"安全护栏触发：前向测距 {front:.2f}m < {min_front:.2f}m")
            return
        if self.guard.get("yaw_limit_enabled"):
            th = float(frame.get("pose", [0, 0, 0])[2])
            ref = float(self.guard.get("ref_yaw_rad", 0.0))
            diff = abs(math.atan2(math.sin(th - ref), math.cos(th - ref))) * 57.29578
            limit = float(self.guard.get("max_yaw_deg", 35.0))
            if diff > limit:
                await self.emergency_stop(f"安全护栏触发：偏航角 {diff:.1f}° 超过阈值 {limit:.0f}°")

    async def dispatch_mission(
        self,
        sx: float,
        sy: float,
        gx: float,
        gy: float,
        retain_map: bool,
        auto_return: Optional[bool] = None,
        keep_recording: bool = False,
        start_theta_deg: float = 0.0,
    ) -> None:
        if self.seq_task and not self.seq_task.done():
            self.seq_task.cancel()

        should_auto_return = (
            bool(auto_return)
            if auto_return is not None
            else (self.auto_return_on_done and not retain_map)
        )

        async def _sequence() -> None:
            self.start_xy = [round(sx, 2), round(sy, 2)]
            self.goal_xy = [round(gx, 2), round(gy, 2)]
            self.pending_return_xy = [round(sx, 2), round(sy, 2)] if should_auto_return else None
            self.leg_label = "return" if keep_recording else "outbound"
            self.live_seen_active = False
            steps: List[tuple[str, str, str]] = []
            if not retain_map:
                deg_int = int(round(start_theta_deg))
                s_cmd = f"S {sx:.2f} {sy:.2f} {deg_int}" if deg_int != 0 else f"S {sx:.2f} {sy:.2f}"
                steps.append((s_cmd, "BT: START", "设置起点、朝向与清图 (S)"))
            steps.append((f"E {gx:.2f} {gy:.2f}", "BT: GOAL", "锁定目标格 (E)"))
            steps.append(("G", "BT: GO", "启动自主导航 (G)"))

            for idx, (cmd, ack, label) in enumerate(steps):
                await self.broadcast(
                    {
                        "type": "handshake",
                        "stage": "waiting",
                        "step": idx + 1,
                        "total": len(steps),
                        "cmd": cmd,
                        "detail": f"正在发送 `{cmd}`，等待 `{ack}` 回显...",
                    }
                )
                ok = await self.send_command_wait_ack(cmd, ack, timeout=5.0)
                if not ok and self.mode == "live":
                    await self.broadcast(
                        {
                            "type": "handshake",
                            "stage": "waiting",
                            "step": idx + 1,
                            "total": len(steps),
                            "cmd": cmd,
                            "detail": f"`{cmd}` 回显超时，正在自动重试一次...",
                        }
                    )
                    ok = await self.send_command_wait_ack(cmd, ack, timeout=5.0)
                if not ok:
                    self.pending_return_xy = None
                    self.leg_label = "idle"
                    if keep_recording:
                        self.stop_recording()
                    await self.broadcast(self.status_snapshot())
                    await self.broadcast(
                        {
                            "type": "handshake",
                            "stage": "error",
                            "cmd": cmd,
                            "detail": f"`{cmd}` 未收到 `{ack}` 回显，已中止后续指令防止丢包！",
                        }
                    )
                    return
                await asyncio.sleep(0.12)

            self.run_started_at = time.time()
            if self.latest_frame:
                self.guard["ref_yaw_rad"] = float(self.latest_frame.get("pose", [0, 0, 0])[2])
            else:
                self.guard["ref_yaw_rad"] = 0.0
            if not keep_recording:
                tag = "roundtrip" if should_auto_return else ("retain" if retain_map else "fresh")
                self.start_recording(tag)
            if self.mode == "sim":
                self.sim_running = True
            await self.broadcast(self.status_snapshot())
            if keep_recording:
                detail = f"自动返程已启动（保留地图 E→G → ({gx:.2f}, {gy:.2f})）"
            elif should_auto_return:
                detail = "握手全部通过（去程建图 + 到站自动保留地图返程），导航运行中"
            else:
                detail = f"握手全部通过（{'保留地图续跑' if retain_map else '全新建图出发'}），导航运行中"
            await self.broadcast(
                {
                    "type": "handshake",
                    "stage": "running",
                    "detail": detail,
                }
            )

        self.seq_task = asyncio.create_task(_sequence())

    # ------------------- Replay Engine -------------------

    def list_sessions(self) -> List[Dict[str, Any]]:
        items = []
        for p in sorted(SESSIONS_DIR.glob("*.jsonl"), reverse=True):
            items.append(
                {
                    "name": p.name,
                    "size_kb": round(p.stat().st_size / 1024.0, 1),
                    "mtime": time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(p.stat().st_mtime)),
                }
            )
        return items

    async def ensure_demo_session(self) -> None:
        """Create a pre-recorded showcase replay from real C firmware stack if sessions dir is empty."""
        if any(SESSIONS_DIR.glob("*.jsonl")):
            return
        exe = await asyncio.to_thread(ensure_sim_binary)

        def _generate() -> None:
            p = subprocess.Popen(
                [str(exe)],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL,
                text=True,
                cwd=str(REPO_ROOT),
            )
            cmds = ["INIT 1 0.35 0.35 3.15 3.15 0", "GO"]
            for _ in range(18):
                cmds.append("STEP 100")
            cmds.extend(["GOAL 0.35 0.35", "GO"])
            for _ in range(14):
                cmds.append("STEP 100")
            cmds.append("QUIT")
            out, _ = p.communicate("\n".join(cmds) + "\n", timeout=6.0)
            demo_path = SESSIONS_DIR / "showcase_diagonal_roundtrip_5x5.jsonl"
            t_cursor = 0.0
            with open(demo_path, "w", encoding="utf-8") as fh:
                fh.write(
                    json.dumps(
                        {
                            "dt": 0.0,
                            "event": {
                                "type": "meta",
                                "title": "5×5 未知迷宫对角探索 (4,0)→(0,4) + 保留地图回程",
                                "mode": "sim",
                            },
                        },
                        ensure_ascii=False,
                    )
                    + "\n"
                )
                for ln in out.splitlines():
                    if not ln.startswith("{"):
                        continue
                    try:
                        ev = json.loads(ln)
                    except json.JSONDecodeError:
                        continue
                    if ev.get("type") == "frame":
                        ev["source"] = "replay"
                        ev["ray_mode"] = "full72"
                        ev["fs"] = 0
                        ev["fs_hex"] = "0x00"
                        t_cursor = round(t_cursor + 0.02, 3)
                    fh.write(json.dumps({"dt": t_cursor, "event": ev}, ensure_ascii=False) + "\n")

        await asyncio.to_thread(_generate)

    async def load_replay(self, filename: str) -> bool:
        target = SESSIONS_DIR / Path(filename).name
        if not target.exists():
            return False
        records: List[Dict[str, Any]] = []
        with open(target, "r", encoding="utf-8") as fh:
            for ln in fh:
                ln = ln.strip()
                if not ln:
                    continue
                try:
                    records.append(json.loads(ln))
                except json.JSONDecodeError:
                    continue
        self.replay_frames = records
        self.replay_idx = 0
        self.replay_name = target.name
        self.replay_playing = False
        await self.broadcast(
            {
                "type": "replay_info",
                "name": self.replay_name,
                "total": len(self.replay_frames),
                "index": 0,
                "playing": False,
            }
        )
        # Emit initial maze/map/first frame
        await self.seek_replay(0)
        return True

    async def seek_replay(self, target_idx: int) -> None:
        if not self.replay_frames:
            return
        idx = max(0, min(len(self.replay_frames) - 1, target_idx))
        last_maze = None
        last_map = None
        last_frame = None
        for i in range(idx + 1):
            ev = self.replay_frames[i].get("event", {})
            et = ev.get("type")
            if et == "maze":
                last_maze = ev
            elif et == "map":
                last_map = ev
            elif et == "frame":
                last_frame = ev
        self.replay_idx = idx
        if last_maze:
            await self.broadcast(last_maze)
        if last_map:
            await self.broadcast(last_map)
        if last_frame:
            await self.broadcast(last_frame)
        await self.broadcast(
            {
                "type": "replay_info",
                "name": self.replay_name,
                "total": len(self.replay_frames),
                "index": self.replay_idx,
                "playing": self.replay_playing,
            }
        )

    async def replay_loop(self) -> None:
        while True:
            if self.mode == "replay" and self.replay_playing and self.replay_frames:
                if self.replay_idx >= len(self.replay_frames) - 1:
                    self.replay_playing = False
                    await self.broadcast(
                        {
                            "type": "replay_info",
                            "name": self.replay_name,
                            "total": len(self.replay_frames),
                            "index": self.replay_idx,
                            "playing": False,
                        }
                    )
                else:
                    cur_dt = float(self.replay_frames[self.replay_idx].get("dt", 0.0))
                    self.replay_idx += 1
                    nxt = self.replay_frames[self.replay_idx]
                    nxt_dt = float(nxt.get("dt", cur_dt))
                    ev = nxt.get("event", {})
                    if ev:
                        await self.broadcast(ev)
                    if self.replay_idx % 10 == 0:
                        await self.broadcast(
                            {
                                "type": "replay_info",
                                "name": self.replay_name,
                                "total": len(self.replay_frames),
                                "index": self.replay_idx,
                                "playing": self.replay_playing,
                            }
                        )
                    wait_s = max(0.0, (nxt_dt - cur_dt) / max(0.25, self.replay_speed))
                    if wait_s > 0.002:
                        await asyncio.sleep(min(0.25, wait_s))
                    continue
            await asyncio.sleep(0.05)

    def status_snapshot(self) -> Dict[str, Any]:
        return {
            "type": "status",
            "mode": self.mode,
            "serial_connected": self.serial_connected,
            "serial_port": self.serial_port,
            "serial_baud": self.serial_baud,
            "start_set_since_connect": self.start_set_since_connect,
            "auto_map_on_done": self.auto_map_on_done,
            "auto_map_live_poll": self.auto_map_live_poll,
            "auto_return_on_done": self.auto_return_on_done,
            "leg_label": self.leg_label,
            "telemetry_silence_s": self.telemetry_silence_s,
            "sim_seed": self.sim_seed,
            "sim_speed": self.sim_speed,
            "guard": self.guard,
            "ports": self.list_serial_ports(),
            "sessions": self.list_sessions(),
        }


hub = RoverHub()
app = FastAPI(title="EBU6470U LiDAR Rover Console")
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_methods=["*"],
    allow_headers=["*"],
)


@app.on_event("startup")
async def on_startup() -> None:
    hub.loop = asyncio.get_running_loop()
    await hub.ensure_demo_session()
    asyncio.create_task(hub.sim_loop())
    asyncio.create_task(hub.replay_loop())
    asyncio.create_task(hub.live_monitor_loop())


@app.get("/api/status")
async def api_status() -> JSONResponse:
    return JSONResponse(hub.status_snapshot())


@app.post("/api/acceptance_note")
async def api_acceptance_note(payload: Dict[str, Any]) -> JSONResponse:
    level = str(payload.get("level", "L1"))
    verdict = str(payload.get("verdict", "PASS"))
    note = str(payload.get("note", "")).strip()
    fr = hub.latest_frame or {}
    pose = fr.get("pose", [0, 0, 0])
    wd = fr.get("wd", [0, 0])
    stamp = time.strftime("%Y-%m-%d %H:%M:%S")
    md_path = REPORTS_DIR / "acceptance_log_2026-12-07.md"
    header_needed = not md_path.exists()
    line = (
        f"| {stamp} | {level} | **{verdict}** | {hub.mode} | "
        f"`({pose[0]:.2f}, {pose[1]:.2f}, {pose[2]:.2f})` | "
        f"`{wd[0]:.2f} / {wd[1]:.2f}` | `{fr.get('hz', 0)}` | `{fr.get('gpk', 0):.1f}` | "
        f"`{fr.get('fs_hex', '0x00')}` | {note or '-'} |\n"
    )
    with open(md_path, "a", encoding="utf-8") as fh:
        if header_needed:
            fh.write("# EBU6470U 阶梯验收与实验记录\n\n")
            fh.write("| 时间 | 级别 | 结果 | 模式 | 最终 Pose (x,y,θ) | 轮位移 L/R (m) | Hz | Gpk (°/s) | 故障位 | 现场备注 |\n")
            fh.write("|---|---|---|---|---|---|---|---|---|---|\n")
        fh.write(line)
    return JSONResponse({"ok": True, "path": str(md_path), "entry": line.strip()})


@app.websocket("/ws")
async def websocket_endpoint(ws: WebSocket) -> None:
    await ws.accept()
    hub.clients.add(ws)
    try:
        await ws.send_text(json.dumps(hub.status_snapshot(), ensure_ascii=False))
        if hub.mode == "sim":
            await hub.ensure_sim_started()
            if hub.sim_maze_cache:
                await ws.send_text(json.dumps(hub.sim_maze_cache, ensure_ascii=False))
            if hub.sim_map_cache:
                await ws.send_text(json.dumps(hub.sim_map_cache, ensure_ascii=False))
            if hub.latest_frame:
                await ws.send_text(json.dumps(hub.latest_frame, ensure_ascii=False))

        while True:
            raw = await ws.receive_text()
            msg = json.loads(raw)
            action = msg.get("action")

            if action == "set_mode":
                new_mode = msg.get("mode", "sim")
                if new_mode in ("sim", "live", "replay"):
                    hub.sim_running = False
                    hub.replay_playing = False
                    hub.mode = new_mode
                    await hub.broadcast(hub.status_snapshot())
                    if new_mode == "sim":
                        await hub.ensure_sim_started()
                        if hub.sim_maze_cache:
                            await hub.broadcast(hub.sim_maze_cache)
                        if hub.sim_map_cache:
                            await hub.broadcast(hub.sim_map_cache)
                    elif new_mode == "replay":
                        sessions = hub.list_sessions()
                        if sessions and not hub.replay_frames:
                            await hub.load_replay(sessions[0]["name"])

            elif action == "list_ports":
                await hub.broadcast(hub.status_snapshot())

            elif action == "connect_serial":
                res = await hub.connect_serial(
                    str(msg.get("port", "COM7")), int(msg.get("baud", 9600))
                )
                await ws.send_text(json.dumps({"type": "serial_result", **res}, ensure_ascii=False))

            elif action == "disconnect_serial":
                await hub.disconnect_serial(manual=True)

            elif action == "dispatch_mission":
                await hub.dispatch_mission(
                    float(msg["sx"]),
                    float(msg["sy"]),
                    float(msg["gx"]),
                    float(msg["gy"]),
                    bool(msg.get("retain_map", False)),
                    msg.get("auto_return") if "auto_return" in msg else None,
                    start_theta_deg=float(msg.get("start_theta_deg", 0.0)),
                )

            elif action == "emergency_stop":
                await hub.emergency_stop(str(msg.get("reason", "手动按下急停 (X)")))

            elif action == "set_lidar_demo":
                await hub.set_lidar_demo(msg.get("cut") is True)

            elif action == "raw_cmd":
                cmd_str = str(msg.get("cmd", "")).strip()
                if cmd_str == "Y2" and hub.mode == "live":
                    hub._write_serial_raw(cmd_str)
                elif cmd_str:
                    await hub.broadcast({"type": "terminal", "dir": "tx", "line": cmd_str})
                    if hub.mode == "live":
                        hub._write_serial_raw(cmd_str)
                    elif hub.mode == "sim":
                        if cmd_str == "X":
                            await hub.emergency_stop("手动停车 (X)")
                        elif cmd_str == "G":
                            await hub._send_sim_cmd("GO")
                        elif cmd_str.upper() == "K":
                            hub.sim_knob_enabled = not hub.sim_knob_enabled
                            permille = hub.sim_knob_permille if hub.sim_knob_enabled else 1000
                            await hub._send_sim_cmd(f"KNOB {permille}")
                            line_ack = (
                                f"BT: KNOB {'on' if hub.sim_knob_enabled else 'off'} "
                                f"raw={hub.sim_knob_raw} permille={hub.sim_knob_permille}"
                            )
                            await hub.broadcast({"type": "terminal", "dir": "rx", "line": line_ack})
                            await hub.broadcast(
                                {
                                    "type": "knob_state",
                                    "enabled": hub.sim_knob_enabled,
                                    "raw": hub.sim_knob_raw,
                                    "permille": hub.sim_knob_permille,
                                }
                            )
                        elif cmd_str.upper() in ("B", "D"):
                            if hub.sim_map_cache:
                                m_copy = dict(hub.sim_map_cache)
                                m_copy["map_source"] = "stm32_map96" if cmd_str.upper() == "D" else "stm32_mb48"
                                m_copy["stm32_kind"] = "MAP96" if cmd_str.upper() == "D" else "MB48"
                                m_copy["stm32_ts"] = time.strftime("%H:%M:%S")
                                await hub.broadcast(m_copy)

            elif action == "sim_set_knob":
                if hub.mode == "sim":
                    raw_v = max(0, min(4095, int(msg.get("raw", 4095))))
                    hub.sim_knob_raw = raw_v
                    scaled = ((raw_v * 1000) + 2047) // 4095
                    hub.sim_knob_permille = 0 if scaled <= 20 else scaled
                    if "enabled" in msg:
                        hub.sim_knob_enabled = bool(msg["enabled"])
                    permille = hub.sim_knob_permille if hub.sim_knob_enabled else 1000
                    await hub._send_sim_cmd(f"KNOB {permille}")
                    await hub.broadcast(
                        {
                            "type": "knob_state",
                            "enabled": hub.sim_knob_enabled,
                            "raw": hub.sim_knob_raw,
                            "permille": hub.sim_knob_permille,
                        }
                    )

            elif action == "sim_inject_fault":
                if hub.mode == "sim":
                    fs_code = int(msg.get("fs", 4))
                    if fs_code == 0:
                        hub.sim_fault_latched = 0
                        hub.sim_lidar_stalled = False
                    else:
                        prev_fs = hub.sim_fault_latched
                        hub.sim_lidar_stalled = (fs_code & 0x04) != 0
                        hub.sim_fault_latched = fs_code
                        hub.sim_running = False
                        await hub._send_sim_cmd("STOP", expected_lines=2)
                        await hub.broadcast(
                            {
                                "type": "fault_event",
                                "fs": fs_code,
                                "fs_hex": f"0x{fs_code:02x}",
                                "was_hex": f"0x{prev_fs:02x}",
                                "es_src": "btn" if (fs_code & 0x01) else "none",
                                "ts": time.strftime("%H:%M:%S"),
                            },
                            record=True,
                        )

            elif action == "update_guard":
                for k in (
                    "enabled",
                    "timeout_s",
                    "min_front_m",
                    "stop_on_fault",
                    "yaw_limit_enabled",
                    "max_yaw_deg",
                ):
                    if k in msg:
                        hub.guard[k] = msg[k]
                await hub.broadcast(hub.status_snapshot())

            elif action == "update_live_options":
                if "auto_map_on_done" in msg:
                    hub.auto_map_on_done = bool(msg["auto_map_on_done"])
                if "auto_map_live_poll" in msg:
                    hub.auto_map_live_poll = bool(msg["auto_map_live_poll"])
                if "auto_return_on_done" in msg:
                    hub.auto_return_on_done = bool(msg["auto_return_on_done"])
                await hub.broadcast(hub.status_snapshot())

            elif action == "sim_seed":
                seed = max(1, int(msg.get("seed", 1)))
                hub.sim_seed = seed
                hub.sim_running = False
                await hub._send_sim_cmd(f"SEED {seed}", expected_lines=3)
                await hub.broadcast(hub.status_snapshot())

            elif action == "sim_speed":
                hub.sim_speed = max(0.25, min(6.0, float(msg.get("speed", 1.0))))
                await hub.broadcast(hub.status_snapshot())

            elif action == "sim_toggle_wall":
                kind = str(msg.get("kind", "v"))
                wx = int(msg.get("x", 1))
                wy = int(msg.get("y", 0))
                await hub._send_sim_cmd(f"TOGGLE_WALL {kind} {wx} {wy}", expected_lines=2)

            elif action == "compute_reference":
                await hub.compute_reference_trajectory(
                    int(msg.get("seed", hub.sim_seed)),
                    float(msg.get("sx", hub.start_xy[0])),
                    float(msg.get("sy", hub.start_xy[1])),
                    float(msg.get("gx", hub.goal_xy[0])),
                    float(msg.get("gy", hub.goal_xy[1])),
                )

            elif action == "clear_reference":
                hub.reference_path = []
                await hub.broadcast({"type": "reference_path", "points": []})

            elif action == "replay_load":
                await hub.load_replay(str(msg.get("name", "")))

            elif action == "replay_play":
                hub.replay_playing = bool(msg.get("playing", True))
                if "speed" in msg:
                    hub.replay_speed = max(0.25, min(6.0, float(msg["speed"])))
                await hub.broadcast(
                    {
                        "type": "replay_info",
                        "name": hub.replay_name,
                        "total": len(hub.replay_frames),
                        "index": hub.replay_idx,
                        "playing": hub.replay_playing,
                    }
                )

            elif action == "replay_seek":
                hub.replay_playing = False
                await hub.seek_replay(int(msg.get("index", 0)))

    except WebSocketDisconnect:
        hub.clients.discard(ws)
    except Exception:
        hub.clients.discard(ws)


if WEB_DIST_DIR.exists():
    app.mount("/assets", StaticFiles(directory=str(WEB_DIST_DIR / "assets")), name="assets")

    @app.get("/{full_path:path}")
    async def serve_spa(full_path: str) -> FileResponse:
        candidate = WEB_DIST_DIR / full_path
        if full_path and candidate.exists() and candidate.is_file():
            return FileResponse(str(candidate))
        return FileResponse(str(WEB_DIST_DIR / "index.html"))


if __name__ == "__main__":
    import uvicorn

    port = int(os.environ.get("PORT", "8765"))
    print(f"EBU6470U LiDAR Rover Console running at http://127.0.0.1:{port}")
    uvicorn.run(app, host="127.0.0.1", port=port, log_level="info")
