@echo off
rem Update: double-click. Gets the latest code from GitHub and rebuilds
rem Wii Party if it was built here before (from the disc it was built from).
setlocal
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\build-party.ps1" -Pull -All
if errorlevel 1 (
    echo.
    echo The update stopped. The message above says where; copy it.
    pause
)
