@echo off
setlocal
if exist "%~dp0dashboard\index.html" (
  start "" "%~dp0dashboard\index.html"
  exit /b 0
)
echo Nedostaje lokalni dashboard. Pogledajte docs\DEMO.md.
pause
exit /b 1
