"""
Virtual STM32 Rover (Mock Bluetooth Serial Device) for offline Live-mode regression testing.

Speaks the exact firmware text protocol over stdin/stdout:
- `S x y` -> `BT: START x,y`
- `E x y` -> `BT: GOAL x,y`
- `G`     -> `BT: GO` (runs at realistic 1 Hz AMR telemetry + 3 Hz 36-beam `L` frames)
- `X`     -> `BT: STOP`
- `B`     -> 48-row 10 cm `MB 48` wall map
- `V`     -> `VIEW` + `VIEW2` 12-sector stationary probe
- `?`     -> immediate `AMR ...` line
- `SILENCE <sec>` -> temporarily mutes telemetry (tests passive silence warning without X)
"""

from __future__ import annotations

import math
import sys
import threading
import time


class MockRover:
    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.running = False
        self.state = "IDLE"
        self.x = 0.35
        self.y = 0.35
        self.th = 0.0
        self.gx = 1.05
        self.gy = 0.35
        self.v = 0.0
        self.w = 0.0
        self.lid_scans = 240
        self.imu_samples = 1200
        self.knob_enabled = False
        self.bench_until = 0.0
        self.knob_raw = 3072
        self.knob_permille = 750
        self.fs = 0
        self.lidar_stalled = False
        self.lidar_cut = False
        self.silence_until = 0.0
        self.stop_evt = threading.Event()
        self.rx_commands: list[str] = []

    def emit(self, line: str) -> None:
        sys.stdout.write(line + "\n")
        sys.stdout.flush()

    def build_l_frame(self) -> str:
        # 36 beams (10 deg step) inside a 3.50m x 3.50m room box
        hex_parts: list[str] = []
        for k in range(36):
            ang = self.th + math.radians(k * 10.0)
            ca, sa = math.cos(ang), math.sin(ang)
            best = 3.95
            if abs(ca) > 1e-4:
                tx = (3.50 - self.x) / ca if ca > 0 else (0.0 - self.x) / ca
                if 0.05 < tx < best:
                    best = tx
            if abs(sa) > 1e-4:
                ty = (3.50 - self.y) / sa if sa > 0 else (0.0 - self.y) / sa
                if 0.05 < ty < best:
                    best = ty
            code = min(254, max(0, int(round((best / 3.95) * 254.0))))
            hex_parts.append(f"{code:02x}")
        return "L " + "".join(hex_parts)

    def emit_amr(self, dl: float = 0.0, dr: float = 0.0) -> None:
        gz = self.w * 57.2958
        gpk = abs(gz) + (4.2 if self.running else 0.1)
        path_n = 14 if self.running else 0
        bench_duty = -1
        if self.bench_until:
            bench_duty = 250 + 300 * self.knob_permille // 1000 if self.knob_raw > 82 else 0
            dl = dr = bench_duty / 1000.0
        self.emit(
            f"AMR st={self.state} run={1 if self.running else 0} "
            f"pose={self.x:.2f},{self.y:.2f},{self.th:.2f} icp=0 map=320 path={path_n} "
            f"np=0.0 diag=0 front=0.72 left=0.35 right=0.34 glo=-20 gd=12 scan=2400 "
            f"cmd={self.v:.2f},{self.w:.2f} imu={self.imu_samples}/0 gz={gz:.1f} gpk={gpk:.1f} bad=0 "
            f"lid=40000/{self.lid_scans}/0 gaps=0 flt=0 rty=0 fs=0x{self.fs:02x} "
            f"knob={self.knob_raw}/{self.knob_permille}/{int(self.knob_enabled)} bs={bench_duty} es={1 if (self.fs & 1) else 0} e1=0 lf={int(self.lidar_cut)} "
            f"hz=4200 oz=8 iz=6 sk=1 mp=2 rb=1 wd={dl:.3f},{dr:.3f} rst=pin"
        )

    def emit_mb48(self) -> None:
        self.emit(f"MB 48 x={self.x:.2f} y={self.y:.2f} th={self.th * 57.2958:.1f} res=0.05")
        # Draw a crisp 3.50m outer box inside 48x48 (10cm cells, origin -0.65m => indices 6..41)
        for y in range(47, -1, -1):
            chars = []
            for x in range(48):
                on_box = (x in (6, 41) and 6 <= y <= 41) or (y in (6, 41) and 6 <= x <= 41)
                on_inner = (x == 20 and 6 <= y <= 28) or (y == 28 and 20 <= x <= 34)
                chars.append("#" if (on_box or on_inner) else " ")
            self.emit(f"{y:02x} {''.join(chars)}")

    def ticker(self) -> None:
        tick_idx = 0
        while not self.stop_evt.is_set():
            time.sleep(0.33)
            tick_idx += 1
            now = time.time()
            with self.lock:
                self.imu_samples += 33
                if self.bench_until and now >= self.bench_until:
                    self.bench_until = 0.0
                    self.emit("BT: BENCH OFF")
                    self.emit_amr()
                if not self.lidar_stalled:
                    self.lid_scans += 3
                if now < self.silence_until:
                    continue
                if self.running:
                    dx = self.gx - self.x
                    dy = self.gy - self.y
                    dist = math.hypot(dx, dy)
                    if dist < 0.14:
                        self.x, self.y = self.gx, self.gy
                        self.v, self.w = 0.0, 0.0
                        self.running = False
                        self.state = "DONE"
                        self.emit_amr(0.08, 0.08)
                        continue
                    target_th = math.atan2(dy, dx)
                    err = math.atan2(math.sin(target_th - self.th), math.cos(target_th - self.th))
                    self.w = max(-1.0, min(1.0, err * 1.8))
                    scale = (self.knob_permille / 1000.0) if self.knob_enabled else 1.0
                    self.v = 0.30 if abs(err) < 0.45 else 0.08
                    dt = 0.33
                    next_th = self.th + self.w * scale * dt
                    self.th = math.atan2(math.sin(next_th), math.cos(next_th))
                    self.x += self.v * scale * math.cos(self.th) * dt
                    self.y += self.v * scale * math.sin(self.th) * dt
                    if not self.lidar_stalled:
                        self.emit(self.build_l_frame())
                    if tick_idx % 3 == 0:
                        step_l = (self.v - 0.08 * self.w) * scale
                        step_r = (self.v + 0.08 * self.w) * scale
                        self.emit_amr(step_l, step_r)
                else:
                    if not self.lidar_stalled:
                        self.emit(self.build_l_frame())
                    if tick_idx % 3 == 0:
                        self.emit_amr(0.0, 0.0)

    def handle_cmd(self, line: str) -> None:
        parts = line.strip().split()
        if not parts:
            return
        cmd = parts[0].upper()
        with self.lock:
            self.rx_commands.append(cmd)
            if cmd == "Y1":
                if not self.running and self.knob_raw <= 82 and not self.fs and not self.bench_until:
                    self.bench_until = time.time() + 1.2
                    self.emit("BT: BENCH ON")
                    self.emit_amr()
                else:
                    self.emit("BT: BENCH REFUSED")
            elif cmd == "Y2":
                if self.bench_until:
                    self.bench_until = time.time() + 1.2
            elif cmd == "Y0":
                if self.bench_until:
                    self.bench_until = 0.0
                    self.emit("BT: BENCH OFF")
                    self.emit_amr()
            elif self.bench_until and cmd not in ("!", "X", "KNOB", "?"):
                self.emit("BT: BENCH LOCK")
            elif cmd == "S" and len(parts) >= 3:
                self.x, self.y, self.th = float(parts[1]), float(parts[2]), 0.0
                self.running = False
                self.state = "IDLE"
                self.emit(f"BT: START {self.x:.2f},{self.y:.2f}")
            elif cmd == "E" and len(parts) >= 3:
                self.gx, self.gy = float(parts[1]), float(parts[2])
                self.running = False
                self.emit(f"BT: GOAL {self.gx:.2f},{self.gy:.2f}")
            elif cmd == "G":
                if self.fs & 1:
                    self.emit("ESTOP: X")
                    return
                self.running = True
                self.state = "TO_EXIT"
                self.emit("BT: GO")
            elif cmd == "!":
                prev_fs = self.fs
                self.lidar_stalled = self.lidar_cut = True
                self.bench_until = 0.0
                self.knob_enabled = False
                self.fs |= 0x05
                self.running = False
                self.v, self.w = 0.0, 0.0
                self.emit("BT: LIDAR CUT")
                self.emit(f"FAULT fs=0x{self.fs:02x} was=0x{prev_fs:02x} es=lid_demo")
                self.emit_amr()
            elif cmd == "J":
                self.lidar_cut = self.lidar_stalled = False
                self.emit("BT: LIDAR ON")
                self.emit_amr()
            elif cmd == "X":
                self.bench_until = 0.0
                self.knob_enabled = False
                self.running = False
                self.v, self.w = 0.0, 0.0
                if self.lidar_cut:
                    self.emit("BT: STOP, LIDAR locked")
                elif self.fs != 0:
                    self.fs = 0
                    self.lidar_stalled = False
                    self.emit("BT: STOP, cleared")
                else:
                    self.emit("BT: STOP")
                self.emit_amr()
            elif cmd == "K":
                self.knob_enabled = not self.knob_enabled
                self.emit(
                    f"BT: KNOB {'on' if self.knob_enabled else 'off'} "
                    f"raw={self.knob_raw} permille={self.knob_permille}"
                )
            elif cmd == "KNOB" and len(parts) >= 2:
                self.knob_raw = max(0, min(4095, int(parts[1])))
                scaled = ((self.knob_raw * 1000) + 2047) // 4095
                self.knob_permille = 0 if scaled <= 20 else scaled
                self.emit_amr(0.0, 0.0)
            elif cmd == "FAULT" and len(parts) >= 2:
                prev_fs = self.fs
                self.fs = int(parts[1], 16) if parts[1].startswith("0x") else int(parts[1])
                self.lidar_stalled = (self.fs & 0x04) != 0
                if self.fs != 0:
                    self.running = False
                    self.v, self.w = 0.0, 0.0
                    self.state = "FAULT"
                self.emit(f"FAULT fs=0x{self.fs:02x} was=0x{prev_fs:02x} es={'btn' if (self.fs & 1) else 'none'}")
                self.emit_amr(0.0, 0.0)
            elif cmd == "B":
                self.emit_mb48()
            elif cmd == "V":
                self.emit("BT: VIEW")
                self.emit("VIEW n=230 front=1.05 left=0.35 right=0.34 near=0.34@-90")
                self.emit("VIEW2 0.35 0.38 0.42 0.34 0.55 1.05 1.05 0.52 0.35 0.40 0.36 0.35")
            elif cmd == "?":
                self.emit("OK")
                self.emit_amr(0.0, 0.0)
            elif cmd == "SILENCE" and len(parts) >= 2:
                self.silence_until = time.time() + float(parts[1])

    def run(self) -> None:
        self.emit("MOCK_ROVER_READY")
        t = threading.Thread(target=self.ticker, daemon=True)
        t.start()
        for raw in sys.stdin:
            self.handle_cmd(raw)
        self.stop_evt.set()


if __name__ == "__main__":
    MockRover().run()
