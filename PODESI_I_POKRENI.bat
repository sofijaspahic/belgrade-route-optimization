@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0START_CONFIG_PANEL.ps1" %*
if errorlevel 1 pause
