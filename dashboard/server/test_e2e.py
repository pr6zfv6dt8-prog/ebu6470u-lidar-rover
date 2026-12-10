"""Automated end-to-end integration test for the EBU6470U Rover Console."""

from __future__ import annotations

import asyncio
import json
import os
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

import websockets

REPO_ROOT = Path(__file__).resolve().parent.parent.parent


def main() -> None:
    env = {**os.environ, "PORT": "18765"}
    proc = subprocess.Popen(
        [sys.executable, "dashboard/server/app.py"],
        cwd=str(REPO_ROOT),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    try:
        for _ in range(40):
            try:
                html = urllib.request.urlopen("http://127.0.0.1:18765/", timeout=1).read().decode("utf-8")
                if '<div id="root">' in html:
                    break
            except Exception:
                time.sleep(0.2)
        else:
            raise RuntimeError("Frontend root index.html failed to load")

        status = json.loads(
            urllib.request.urlopen("http://127.0.0.1:18765/api/status", timeout=2).read().decode("utf-8")
        )
        assert status["mode"] == "sim", status
        assert len(status["sessions"]) >= 1, status

        async def ws_flow() -> None:
            async with websockets.connect("ws://127.0.0.1:18765/ws") as ws:
                async def receive_until(predicate):
                    async with asyncio.timeout(7.0):
                        while True:
                            msg = json.loads(await ws.recv())
                            if predicate(msg):
                                return msg

                async def check_lidar_estop(mode):
                    await ws.send(json.dumps({"action": "dispatch_mission", "sx": 0.35, "sy": 0.35,
                                              "gx": 1.05, "gy": 0.35, "retain_map": False, "auto_return": False}))
                    await receive_until(lambda m: m["type"] == "frame" and m.get("source") == mode
                                        and m.get("run") == 1 and any(abs(v) > 0.02 for v in m["wheel_meas"]))
                    await ws.send(json.dumps({"action": "set_lidar_demo", "cut": True}))
                    stopped = await receive_until(lambda m: m["type"] == "frame" and m.get("lidar_cut") == 1)
                    assert stopped["run"] == 0 and stopped["fs"] == 5 and stopped["estop"] == 1, stopped
                    assert stopped["wheel_meas"] == [0.0, 0.0] and stopped["wheel_target"] == [0.0, 0.0], stopped
                    if mode == "sim":
                        assert stopped["rays"] == [], stopped
                    await ws.send(json.dumps({"action": "emergency_stop"}))
                    await receive_until(lambda m: m["type"] == "terminal" and m.get("line") == "BT: STOP, LIDAR locked")
                    await ws.send(json.dumps({"action": "set_lidar_demo", "cut": False}))
                    restored = await receive_until(lambda m: m["type"] == "frame" and m.get("lidar_cut") == 0
                                                   and m.get("estop") == 1)
                    assert restored["run"] == 0 and restored["pose"] == stopped["pose"], restored
                    await ws.send(json.dumps({"action": "raw_cmd", "cmd": "G"}))
                    await receive_until(lambda m: m["type"] == "terminal" and m.get("line") == "ESTOP: X")
                    await ws.send(json.dumps({"action": "emergency_stop"}))
                    cleared = await receive_until(lambda m: m["type"] == "frame" and m.get("lidar_cut") == 0
                                                  and m.get("estop") == 0)
                    assert cleared["run"] == 0 and cleared["fs"] == 0, cleared

                seen = set()
                for _ in range(4):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 8.0))
                    seen.add(msg["type"])
                assert {"status", "maze", "map", "frame"}.issubset(seen), seen

                await ws.send(
                    json.dumps(
                        {
                            "action": "dispatch_mission",
                            "sx": 0.35,
                            "sy": 0.35,
                            "gx": 1.05,
                            "gy": 0.35,
                            "retain_map": False,
                        }
                    )
                )

                running_frames = 0
                handshake_running = False
                moving = False
                t0 = time.time()
                while time.time() - t0 < 5.0 and (running_frames < 10 or not moving):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                    if msg["type"] == "handshake" and msg.get("stage") == "running":
                        handshake_running = True
                    elif msg["type"] == "frame" and msg.get("run") == 1:
                        assert len(msg.get("rays", [])) == 72
                        running_frames += 1
                        moving |= max(map(abs, msg['wheel_meas'])) > 0.05

                assert handshake_running and running_frames >= 10, (handshake_running, running_frames)

                assert moving, 'C-Sim wheels did not move before the knob test'
                # The zero setting must stop the simulated wheels, including the physical model.
                await ws.send(json.dumps({"action": "sim_set_knob", "raw": 0, "enabled": True}))
                stop_deadline = time.monotonic() + 3.0
                while time.monotonic() < stop_deadline:
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                    if (
                        msg.get("source") == "sim" and msg.get("run") == 1
                        and msg.get("knob_enabled") is True and msg.get("knob_permille") == 0
                        and max(map(abs, msg["cmd"])) > 0.05
                        and msg.get("wheel_target") == msg.get("wheel_meas") == [0.0, 0.0]
                    ):
                        break
                else:
                    raise AssertionError("C-Sim wheels did not stop with the knob at zero")
                await ws.send(json.dumps({"action": "sim_set_knob", "raw": 4095, "enabled": False}))

                await ws.send(json.dumps({"action": "compute_reference", "seed": 1, "sx": 0.35, "sy": 0.35, "gx": 3.15, "gy": 3.15}))
                got_ref = False
                for _ in range(25):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 4.0))
                    if msg["type"] == "reference_path" and len(msg.get("points", [])) > 5:
                        got_ref = True
                        break
                assert got_ref, "Reference trajectory failed"

                await ws.send(json.dumps({"action": "emergency_stop", "reason": "E2E automated check"}))
                got_alert = False
                for _ in range(20):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                    if msg["type"] == "guard_alert":
                        got_alert = True
                        break
                assert got_alert, "Emergency stop alert missing"
                await check_lidar_estop("sim")

                # --- Part 2: Live-mode Mock Rover regression (1Hz AMR + L36 + Auto-map on DONE + Passive Silence) ---
                await ws.send(json.dumps({"action": "set_mode", "mode": "live"}))
                await ws.send(json.dumps({"action": "connect_serial", "port": "MOCK-ROVER", "baud": 9600}))
                connected = False
                for _ in range(15):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
                    if msg.get("type") == "serial_result" and msg.get("ok"):
                        connected = True
                        break
                assert connected, "MOCK-ROVER failed to connect"

                await ws.send(
                    json.dumps(
                        {
                            "action": "dispatch_mission",
                            "sx": 0.35,
                            "sy": 0.35,
                            "gx": 1.05,
                            "gy": 0.35,
                            "retain_map": False,
                        }
                    )
                )
                got_l36 = False
                got_done = False
                got_auto_map = False
                got_host_map_src = False
                got_stm32_map_src = False
                got_wheel_speeds = False
                t_live = time.time()
                while time.time() - t_live < 9.0 and not (
                    got_l36 and got_done and got_auto_map and got_stm32_map_src and got_wheel_speeds
                ):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
                    if msg["type"] == "lidar36" and len(msg.get("rays", [])) == 36:
                        got_l36 = True
                    elif msg["type"] == "frame":
                        if "wheel_target" in msg and "wheel_meas" in msg and "knob_raw" in msg and "path_len" in msg:
                            got_wheel_speeds = True
                        if msg.get("state") == "DONE":
                            got_done = True
                    elif msg["type"] == "map":
                        if msg.get("map_source") == "host_l36" and "host_rle" in msg:
                            got_host_map_src = True
                        if got_done and int(msg.get("occ", 0)) > 80:
                            got_auto_map = True
                            if msg.get("map_source") == "stm32_mb48" and int(msg.get("stm32_occ", 0)) > 80:
                                got_stm32_map_src = True
                assert got_l36 and got_done and got_auto_map, (got_l36, got_done, got_auto_map)
                assert got_host_map_src and got_stm32_map_src and got_wheel_speeds, (
                    got_host_map_src,
                    got_stm32_map_src,
                    got_wheel_speeds,
                )
                await check_lidar_estop("live")

                # Verify potentiometer knob reading (`K` toggle + `KNOB 2048` live sync)
                await ws.send(json.dumps({"action": "raw_cmd", "cmd": "K"}))
                await ws.send(json.dumps({"action": "raw_cmd", "cmd": "KNOB 2048"}))
                got_knob_evt = False
                got_knob_frame = False
                t_knob = time.time()
                while time.time() - t_knob < 3.5 and not (got_knob_evt and got_knob_frame):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                    if msg.get("type") == "knob_state" and msg.get("enabled") is True:
                        got_knob_evt = True
                    elif (
                        msg.get("source") == "live" and msg.get("knob_enabled") is True
                        and msg.get("knob_raw") == 2048 and msg.get("knob_permille") == 500
                    ):
                        got_knob_frame = True
                assert got_knob_evt and got_knob_frame, (got_knob_evt, got_knob_frame)

                async def wait_message(predicate):
                    async with asyncio.timeout(4.0):
                        while True:
                            frame = json.loads(await ws.recv())
                            if predicate(frame):
                                return frame

                async def raw(cmd):
                    await ws.send(json.dumps({"action": "raw_cmd", "cmd": cmd}))

                async def bench_frame(duty):
                    return await wait_message(lambda frame: frame.get("type") == "frame"
                                              and frame.get("bench_duty") == duty)

                async def terminal(line):
                    await wait_message(lambda msg: msg.get("type") == "terminal"
                                       and msg.get("line") == line)

                await raw("Y1")
                await terminal("BT: BENCH REFUSED")
                await raw("KNOB 0")
                await raw("Y1")
                idle = await bench_frame(0)
                assert idle["run"] == 0 and idle["wheel_meas"] == [0, 0], idle
                await raw("Y2")
                await raw("G")
                await terminal("BT: BENCH LOCK")
                await raw("KNOB 1024")
                slow = await bench_frame(325)
                await raw("Y2")
                await raw("KNOB 3072")
                fast = await bench_frame(475)
                assert fast["pose"] == slow["pose"] == idle["pose"], fast
                assert fast["run"] == slow["run"] == 0, fast
                assert all(hi > lo > 0 for lo, hi in zip(slow["wheel_meas"], fast["wheel_meas"])), (slow, fast)
                await raw("KNOB 0")
                await bench_frame(0)
                await raw("KNOB 3072")
                await bench_frame(475)
                # Let the heartbeat expire while the knob remains high.
                stopped = await bench_frame(-1)
                assert stopped["wheel_meas"] == [0, 0] and stopped["run"] == 0, stopped
                await raw("Y2")
                await bench_frame(-1)
                await raw("KNOB 0")
                await raw("Y1")
                await bench_frame(0)
                await raw("Y0")
                await bench_frame(-1)

                # LiDAR emergency stop has priority even during raised-wheel motion.
                await raw("Y1")
                await bench_frame(0)
                await raw("KNOB 2048")
                moving = await bench_frame(400)
                assert all(v > 0 for v in moving["wheel_meas"]), moving
                lidar_packet = await wait_message(lambda m: m.get("type") == "lidar36")
                assert len(lidar_packet["raw"]) == 74 and lidar_packet["ts"], lidar_packet
                await ws.send(json.dumps({"action": "set_lidar_demo", "cut": True}))
                stopped_fault = await wait_message(lambda m: m.get("type") == "frame"
                    and m.get("lidar_cut") == 1 and m.get("bench_duty") == -1)
                assert stopped_fault["fs"] == 5 and stopped_fault["run"] == 0, stopped_fault
                assert stopped_fault["wheel_meas"] == [0.0, 0.0], stopped_fault
                assert stopped_fault["knob_enabled"] is False, stopped_fault
                await raw("KNOB 0")
                await raw("Y1")
                await terminal("BT: BENCH REFUSED")
                await ws.send(json.dumps({"action": "set_lidar_demo", "cut": False}))
                await terminal("BT: LIDAR ON")
                await raw("X")
                await terminal("BT: STOP, cleared")

                # Verify fault-stop sequence (`FAULT 0x04` -> fault_event + fs=0x04 + run=0 + wheel_meas=0)
                await ws.send(json.dumps({"action": "raw_cmd", "cmd": "FAULT 0x04"}))
                got_fault_evt = False
                got_fault_frame = False
                t_flt = time.time()
                while time.time() - t_flt < 3.5 and not (got_fault_evt and got_fault_frame):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                    if msg.get("type") == "fault_event" and msg.get("fs") == 4:
                        got_fault_evt = True
                    elif (
                        msg.get("type") == "frame"
                        and msg.get("fs") == 4
                        and msg.get("run") == 0
                        and msg.get("wheel_meas") == [0.0, 0.0]
                    ):
                        got_fault_frame = True
                assert got_fault_evt and got_fault_frame, (got_fault_evt, got_fault_frame)
                await ws.send(json.dumps({"action": "raw_cmd", "cmd": "X"}))

                # Verify passive telemetry silence warning NEVER auto-sends X / guard_alert
                await ws.send(json.dumps({"action": "raw_cmd", "cmd": "SILENCE 4.5"}))
                got_silence = False
                unexpected_stop = False
                t_sil = time.time()
                while time.time() - t_sil < 5.2 and not got_silence:
                    try:
                        msg = json.loads(await asyncio.wait_for(ws.recv(), 1.5))
                    except asyncio.TimeoutError:
                        continue
                    if msg["type"] == "telemetry_silence" and float(msg.get("silence_s", 0)) >= 3.0:
                        got_silence = True
                    elif msg["type"] == "guard_alert":
                        unexpected_stop = True
                assert got_silence and not unexpected_stop, (got_silence, unexpected_stop)
                await ws.send(json.dumps({"action": "disconnect_serial"}))

        asyncio.run(ws_flow())
        print("E2E_ALL_CHECKS_PASSED")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=4)
        except subprocess.TimeoutExpired:
            proc.kill()


if __name__ == "__main__":
    main()
