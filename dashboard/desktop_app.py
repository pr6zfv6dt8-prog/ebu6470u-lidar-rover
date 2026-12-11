"""
EBU6470U LiDAR Rover Windows Desktop Application Host.

Runs the FastAPI + WebSocket backend in an embedded background thread and opens
the 2D/3D showcase & live-control console inside a native standalone Windows
desktop window (pywebview / Edge WebView2), with automatic fallback to Edge or
Chrome --app mode if pywebview is unavailable.
"""

from __future__ import annotations

import asyncio
import importlib.util
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request
from pathlib import Path
from typing import Optional

import uvicorn

DASHBOARD_DIR = Path(__file__).resolve().parent
REPO_ROOT = DASHBOARD_DIR.parent
SERVER_APP_PATH = DASHBOARD_DIR / "server" / "app.py"
ICON_PATH = DASHBOARD_DIR / "assets" / "rover_app.ico"
APP_TITLE = "EBU6470U LiDAR Rover Console"
PREFERRED_PORT = 8765


def find_free_port(start: int = PREFERRED_PORT, span: int = 20) -> int:
    for port in range(start, start + span):
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            try:
                s.bind(("127.0.0.1", port))
                return port
            except OSError:
                continue
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


def load_backend_module():
    spec = importlib.util.spec_from_file_location("ebu6470u_dashboard_app", str(SERVER_APP_PATH))
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Unable to load backend from {SERVER_APP_PATH}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = mod
    spec.loader.exec_module(mod)
    return mod


def wait_for_server(port: int, timeout_s: float = 12.0) -> bool:
    url = f"http://127.0.0.1:{port}/api/status"
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        try:
            with opener.open(url, timeout=1.0) as resp:
                if resp.status == 200:
                    return True
        except Exception:
            time.sleep(0.15)
    return False


def find_app_browser() -> Optional[str]:
    candidates = [
        r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
        r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
        r"C:\Program Files\Google\Chrome\Application\chrome.exe",
        r"C:\Program Files (x86)\Google\Chrome\Application\chrome.exe",
    ]
    for path in candidates:
        if os.path.isfile(path):
            return path
    for name in ("msedge", "chrome"):
        found = shutil.which(name)
        if found:
            return found
    return None


def launch_browser_app_mode(url: str) -> None:
    browser = find_app_browser()
    if not browser:
        os.startfile(url)  # type: ignore[attr-defined]
        while True:
            time.sleep(1.0)
    profile_dir = tempfile.mkdtemp(prefix="ebu6470u_rover_app_")
    try:
        proc = subprocess.Popen(
            [
                browser,
                f"--app={url}",
                "--window-size=1440,900",
                f"--user-data-dir={profile_dir}",
                "--no-first-run",
                "--no-default-browser-check",
                "--disable-features=TranslateUI",
            ]
        )
        proc.wait()
    finally:
        shutil.rmtree(profile_dir, ignore_errors=True)


def set_windows_app_id() -> None:
    if os.name != "nt":
        return
    try:
        import ctypes

        ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("EBU6470U.LidarRover.Console.1")
    except Exception:
        pass


def main() -> int:
    for proxy_key in ("HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy"):
        os.environ.pop(proxy_key, None)
    os.environ["NO_PROXY"] = "127.0.0.1,localhost"
    os.chdir(str(REPO_ROOT))
    if sys.stdout is None or sys.stderr is None:
        log_fh = open(DASHBOARD_DIR / "desktop_app.log", "a", encoding="utf-8")
        if sys.stdout is None:
            sys.stdout = log_fh
        if sys.stderr is None:
            sys.stderr = log_fh
    set_windows_app_id()

    backend = load_backend_module()
    port = find_free_port(PREFERRED_PORT)
    url = f"http://127.0.0.1:{port}"

    config = uvicorn.Config(
        backend.app,
        host="127.0.0.1",
        port=port,
        log_level="warning",
        log_config=None,
        access_log=False,
    )
    server = uvicorn.Server(config)
    server.install_signal_handlers = lambda: None  # type: ignore[assignment]

    srv_thread = threading.Thread(target=server.run, name="rover-backend", daemon=True)
    srv_thread.start()

    if not wait_for_server(port, timeout_s=15.0):
        server.should_exit = True
        return 1

    def shutdown_backend() -> None:
        hub = getattr(backend, "hub", None)
        if hub is not None and getattr(hub, "loop", None) is not None:
            try:
                if getattr(hub, "serial_connected", False):
                    fut = asyncio.run_coroutine_threadsafe(
                        hub.emergency_stop("桌面应用关闭，自动急停 (X)"), hub.loop
                    )
                    fut.result(timeout=2.0)
                    fut2 = asyncio.run_coroutine_threadsafe(hub.disconnect_serial(), hub.loop)
                    fut2.result(timeout=2.0)
                if getattr(hub, "sim_proc", None) is not None:
                    fut3 = asyncio.run_coroutine_threadsafe(hub.stop_sim(), hub.loop)
                    fut3.result(timeout=2.0)
            except Exception:
                pass
        server.should_exit = True
        srv_thread.join(timeout=3.0)

    try:
        try:
            import webview  # type: ignore[import-not-found]
        except Exception:
            webview = None

        if webview is not None:
            window = webview.create_window(
                APP_TITLE,
                url=url,
                width=1440,
                height=900,
                min_size=(1080, 680),
                background_color="#060a12",
                text_select=True,
            )
            icon_arg = str(ICON_PATH) if ICON_PATH.exists() else None
            try:
                if icon_arg:
                    webview.start(gui="edgechromium", icon=icon_arg)
                else:
                    webview.start(gui="edgechromium")
            except TypeError:
                webview.start(gui="edgechromium")
            except Exception:
                launch_browser_app_mode(url)
            del window
        else:
            launch_browser_app_mode(url)
    finally:
        shutdown_backend()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
