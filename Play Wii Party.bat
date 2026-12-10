@echo off
rem Play Wii Party: double-click. Starts the game; the first time (or if it
rem isn't built yet) it builds it first, which takes a while.
setlocal
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\build-party.ps1" -Game wiiparty -Play %*
if errorlevel 1 (
    echo.
    echo The build stopped. The message above says where; copy it.
    pause
)
