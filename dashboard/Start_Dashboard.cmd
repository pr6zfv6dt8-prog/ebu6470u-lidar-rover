@echo off
chcp 65001 >nul
cd /d "%~dp0\.."
set "PY_EXE=python"
where python >nul 2>nul
if errorlevel 1 (
    if exist "D:\DevTools\Python314\tools\python.exe" set "PY_EXE=D:\DevTools\Python314\tools\python.exe"
)
echo Starting EBU6470U LiDAR Rover Showcase Console at http://127.0.0.1:8765 ...
start "" "http://127.0.0.1:8765"
"%PY_EXE%" dashboard\server\app.py
pause
