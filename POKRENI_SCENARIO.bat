@echo off
cd /d "%~dp0"
set "SCENARIO=%~1"
if "%SCENARIO%"=="" set "SCENARIO=configs\belgrade_small.yaml"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0START_SCENARIO.ps1" -Config "%SCENARIO%"
pause
