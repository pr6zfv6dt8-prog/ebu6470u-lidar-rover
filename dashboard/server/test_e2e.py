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
