@echo off
REM ===========================================================================
REM  push.bat - commit everything and push to GitHub.
REM  Double-click, or run:  push.bat "your commit message"
REM  Repo: https://github.com/sachinxp/NXC_tpms_CYD.git
REM ===========================================================================
setlocal
cd /d "%~dp0"

where git >nul 2>nul
if errorlevel 1 ( echo Git not found. Install "Git for Windows" first. & pause & exit /b 1 )

if not exist ".git" (
  echo Initializing repository...
  git init
)

REM Set a local identity only if none is configured (does not touch global).
git config user.name  >nul 2>nul || git config user.name  "Nex"
git config user.email >nul 2>nul || git config user.email "nexautomations@gmail.com"

REM Point origin at the target repo (add or update).
git remote get-url origin >nul 2>nul
if errorlevel 1 (
  git remote add origin https://github.com/sachinxp/NXC_tpms_CYD.git
) else (
  git remote set-url origin https://github.com/sachinxp/NXC_tpms_CYD.git
)

set "MSG=%*"
if "%MSG%"=="" set "MSG=NX TPMS CYD: UI/alarms/packet editor/Wi-Fi portal, docs, no startup touch cal"

git add -A
git commit -m "%MSG%"

git branch -M main
echo.
echo Pushing to origin/main ...
git push -u origin main
if errorlevel 1 (
  echo.
  echo *** Push was rejected. ***
  echo If the GitHub repo already has commits ^(e.g. an initial README^), run:
  echo     git pull --rebase origin main
  echo and then double-click push.bat again.
  echo To overwrite the remote with this local copy ^(careful^):
  echo     git push -u origin main --force
)
echo.
pause
