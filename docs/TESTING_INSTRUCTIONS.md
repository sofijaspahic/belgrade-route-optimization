# Smart Belgrade — uputstvo za testiranje

Sve komande se izvršavaju iz korena projekta.

## Jedna komanda na Windowsu

Dvoklik:

```text
POKRENI_VALIDACIJU.bat
```

Ili PowerShell:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\RUN_VALIDATION.ps1
```

Ovo radi build, CTest i svih 213 release testova.

Ako je izvršen provereni build i želi se samo release suite:

```powershell
.\RUN_VALIDATION.ps1 -SkipBuild
```

## Ručni build i postojeći CTest

```powershell
.\START_WINDOWS.ps1 -NoVisualization -NoIntersection
```

Build koristi kratku putanju pod `%LOCALAPPDATA%\SmartBelgradeBuild`, čime se
izbegava Windows limit dužine object putanje. Izvršni fajlovi se kopiraju u
`bin`.

## Samo kompletan release suite

```powershell
C:\Users\kicam\AppData\Local\Programs\Python\Python314\python.exe `
  tests\run_comprehensive_validation.py
```

Generiše:

- `results/test_results/test_manifest.csv`
- `results/test_results/test_results.csv`
- `results/test_results/full_validation.log`
- `results/test_results/logs/`

## Važni pojedinačni scenariji

```powershell
.\bin\crowdless.exe belgrade configs\belgrade_smoke.yaml --root . --threads 4 --headless
.\bin\crowdless.exe belgrade configs\belgrade_central.yaml --root . --threads 4 --headless
.\bin\crowdless.exe belgrade configs\belgrade_tourist.yaml --root . --threads 4 --headless
.\bin\crowdless.exe intersection configs\palata_nauke_intersection.yaml --root .
```

## Routing probe

```powershell
.\bin\route_probe.exe tests\data\network 0 3 car distance
.\bin\route_probe.exe tests\data\network 0 3 car congestion --delays 0:120:10
```

## Validacija konfiguracionog panela

```powershell
py src\config_panel.py --check
```

Interaktivno pokretanje:

```text
PODESI_I_POKRENI.bat
```

Klikovi u GUI-u se proveravaju ručno; parser i runtime primena su automatski
pokriveni.

## Vizualizacija i profil

```powershell
py src\visualize_belgrade.py `
  results\outputs\belgrade_central\trajectories.csv `
  --nodes data\belgrade\nodes.csv `
  --roads data\belgrade\roads.csv `
  --config configs\belgrade_central.yaml --profile --no-show
```

Bez `--no-show` otvara se interaktivni prozor.

## Tumačenje rezultata

Release prolazi samo kada runner završi kodom 0 i zbir pokaže nula FAIL i nula
ERROR. `SKIP` se ne pretvara u PASS; razlog mora biti zabeležen u CSV-u.
