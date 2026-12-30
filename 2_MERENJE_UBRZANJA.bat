@echo off
setlocal
chcp 65001 >nul
cd /d "%~dp0" || exit /b 1
echo FineTech - Monte Karlo testovi i merenje ubrzanja
echo Zatvori ostale programe. Merenje moze da traje i vise od pola sata.
bin\test_monte_carlo.exe || goto error
bin\run_monte_carlo.exe configs\hpc\monte_carlo_benchmark.yaml --root . || goto error
echo.
echo Rezultat je u results\outputs\monte_carlo_benchmark\benchmark.csv
python tools\plot_monte_carlo.py results\outputs\monte_carlo_benchmark || echo Za grafikone je potreban Python sa paketom matplotlib.
pause
exit /b 0
:error
echo Pokretanje nije uspelo. Sacuvaj poruku iz ovog prozora.
pause
exit /b 1
