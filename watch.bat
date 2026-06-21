@echo off
REM Launches watch.ps1 - auto re-flashes COM8 every time you save a source file.
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0watch.ps1"
pause
