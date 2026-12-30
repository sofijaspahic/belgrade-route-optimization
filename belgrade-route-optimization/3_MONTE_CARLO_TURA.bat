@echo off
setlocal
chcp 65001 >nul
cd /d "%~dp0" || exit /b 1
echo FineTech - glavni Monte Karlo ogled (280 scenarija za izbor, 30 za proveru)
bin\run_monte_carlo.exe configs\hpc\monte_carlo_ture.yaml --root . --threads %NUMBER_OF_PROCESSORS% || goto error
echo.
echo Rezultati su u results\outputs\monte_carlo_ture
python tools\plot_monte_carlo.py results\outputs\monte_carlo_ture || echo Za grafikone je potreban Python sa paketom matplotlib.
pause
exit /b 0
:error
echo Pokretanje nije uspelo. Sacuvaj poruku iz ovog prozora.
pause
exit /b 1
