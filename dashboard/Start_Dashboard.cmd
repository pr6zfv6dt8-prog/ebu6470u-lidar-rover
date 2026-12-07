@echo off
chcp 65001 >nul
cd /d "%~dp0\.."
echo Starting EBU6470U LiDAR Rover Showcase Console at http://127.0.0.1:8765 ...
start "" "http://127.0.0.1:8765"
python dashboard\server\app.py
pause
