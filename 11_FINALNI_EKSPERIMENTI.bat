@echo off
setlocal
cd /d "%~dp0" || exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0POKRENI_FINALNE_EKSPERIMENTE.ps1" -Mode smoke
set "rc=%errorlevel%"
pause
exit /b %rc%
