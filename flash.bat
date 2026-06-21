@echo off
REM ===========================================================================
REM  flash.bat - one-click build + upload + serial monitor (COM8).
REM  Double-click this file in Explorer, or run it from a terminal.
REM ===========================================================================
setlocal
cd /d "%~dp0"

REM Locate the PlatformIO CLI (PATH, or the VS Code-bundled copy).
set "PIO=pio"
where pio >nul 2>nul
if errorlevel 1 set "PIO=%USERPROFILE%\.platformio\penv\Scripts\pio.exe"
if not exist "%PIO%" if "%PIO:~0,1%"=="C" (
  echo Could not find PlatformIO ^(pio^). Install the PlatformIO IDE extension
  echo in VS Code, or add pio to your PATH, then run this again.
  pause & exit /b 1
)

echo === Building + uploading to COM8 ===
"%PIO%" run -t upload
if errorlevel 1 (
  echo.
  echo *** UPLOAD FAILED ***
  echo - Hold the BOOT button while it says "Connecting...", then release.
  echo - If it keeps failing, lower upload_speed to 460800 in platformio.ini.
  pause & exit /b 1
)

echo.
echo === Opening serial monitor ^(Ctrl+C to quit^) ===
"%PIO%" device monitor
pause
