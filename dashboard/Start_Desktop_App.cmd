@echo off
chcp 65001 >nul
cd /d "%~dp0\.."
if exist "dashboard\EBU6470U_Rover_App.exe" (
    start "" "dashboard\EBU6470U_Rover_App.exe"
    exit /b 0
)
set "PY_EXE=pythonw"
where pythonw >nul 2>nul
if errorlevel 1 (
    if exist "D:\DevTools\Python314\tools\pythonw.exe" (
        set "PY_EXE=D:\DevTools\Python314\tools\pythonw.exe"
    ) else (
        set "PY_EXE=python"
    )
)
start "" "%PY_EXE%" "dashboard\desktop_app.py"
