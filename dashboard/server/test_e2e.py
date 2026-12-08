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
                seen = set()
                for _ in range(4):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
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
                t0 = time.time()
                while time.time() - t0 < 5.0 and running_frames < 10:
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                    if msg["type"] == "handshake" and msg.get("stage") == "running":
                        handshake_running = True
                    elif msg["type"] == "frame" and msg.get("run") == 1:
                        assert len(msg.get("rays", [])) == 72
                        running_frames += 1

                assert handshake_running and running_frames >= 10, (handshake_running, running_frames)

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
                t_live = time.time()
                while time.time() - t_live < 9.0 and not (got_l36 and got_done and got_auto_map):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
                    if msg["type"] == "lidar36" and len(msg.get("rays", [])) == 36:
                        got_l36 = True
                    elif msg["type"] == "frame" and msg.get("state") == "DONE":
                        got_done = True
                    elif msg["type"] == "map" and got_done and int(msg.get("occ", 0)) > 80:
                        got_auto_map = True
                assert got_l36 and got_done and got_auto_map, (got_l36, got_done, got_auto_map)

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
