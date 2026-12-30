# Završna integracija FineTech · 28.12.2026.

## Izvor i obuhvat

Osnova je `integration/final-release` na `06fa899`. Identifikator se poklapa sa komentarom dostavljene arhive FineTech-integration-final-release.zip i sa zapisom o pokretanju extended. U [završnom izveštaju](izvestaj.md) objedinjeni su nalazi i prilozi. Prethodni tekst o simulatoru sačuvan je kao [izvestaj_simulatora.md](izvestaj_simulatora.md). Ažurirani su README, dnevnik, evidencija, [provera pravilnika](USKLADJENOST.md), verzije paketa i uputstva za podatke. Nisu menjani simulator, generator, statističke metode ni optimizator.

| Lokalni izvor | Upotreba |
|---|---|
| `final_extended_20261228_001157/session_20261228_001157_729769` | Glavni HPC i MC rezultati, [tabele i grafikoni](../results/figures/extended/). Dnevnik beleži 00:11:57–02:08:03 CET, 134 koraka, 69.668 poziva, 0 nezavršenih tura. |
| `final_standard_20261227_170339/session_20261227_170339_651128` | Prethodna kampanja. Ponovljeno je svih 8.400 zapisa D, četiri profila G i obe matrice od po 280 scenarija. Prvih 1.000 scenarija F se ponavlja sa novim težinama. |
| `task5_20261227_234714_483035` | [Direktni ogled](../results/figures/task5/summary.csv) ostaje izdvojen. Porede se tri redosleda, 360 završenih obilazaka i ušteda 63,31 min. |
| FineTech-dashboard.zip | Preuzeti moduli, stil, šablon, Fira Sans uz OFL, lokalni snimci, odgovarajući YAML fajlovi i delovi alata i vodiča. Stari JSON i HTML koristili su minimal. Dodatna merenja iz arhive bez dovoljne izvorne provere nisu uključena u zaključke. |

[Graditelj](../tools/build_dashboard.py) koristi izričito zadate sesije. Dodati su promena kampanje, slabo skaliranje, pregled varijanse sa negativnim vrednostima, RE, RMSE, isticanje pogotka cilja i odvojena validacija simulatorom. [Izvoz tabela](../tools/release_tables.py) zadržava agregate i dodaje poređenje varijansi i udela mreže. U odnosu na početni zadatak nema važnih brojčanih neslaganja. Preciznije, maksimum za ceo ogled je na 20 niti. Na 22 niti zaokruživanjem se takođe dobija 6,42×. Odvojeni računski deo daje 9,91×.

## Provere izvršene 28.12.

- Nova konfiguracija i Release build u `build-final-clean`, GCC 15.2, OpenMP 4.5, RVO2, bez opcionog viewer-a. CTest 20/20. Dodatna Python validacija 227/227, bez grešaka i preskakanja.
- `POKRENI_INTEGRACIJU.ps1` je ponovio CTest (20/20) i završio kratku probu `integracija_20261228_115529_494` sa osam scenarija na jednoj i četiri niti i proverom ruta na četiri scenarija.
- Iz sačuvanih ulaza ponovljene su analize scaling, mc, route_data, adaptive i combined. Ponovo izračunate CSV tabele se podudaraju sa sesijom. Provereno je svih devet koordinata na 69.668 zapisa. Iz sačuvanih podataka ponovo su dobijeni isti paired.csv i summary.csv direktnog ogleda. Nije ponovljena nijedna velika kampanja.
- [Test prikaza](../tests/dashboard.cjs) u Chrome-u 159 bez mreže, 1920 × 1080. Proverene su kartice, izbor obe kampanje i veličina, blok i ceo ogled, slabo skaliranje, mere rizika i adaptacija, tri potražnje, pauza, restart, vremenska linija, oba RVO2 videa, algoritmi, λ i prezentacija napred i nazad. Prvobitni problem čitanja položaja pre prvog zapisa i višak visine u adaptivnom prikazu su ispravljeni. Ponovljena provera prenosive kopije je prošla.
- Provereni su relativni linkovi dokumentacije i PNG/SVG parovi. Spoljne publikacije navedene su uz tvrdnje. Dostupnost svih eksternih URL-ova iz istorijskih priloga nije testirana.

Za ponavljanje opcionog testa na razvojnom računaru sa Chrome-om i Node-om korišćeni su Node 24.22.2 i playwright-core 1.66.1. Biblioteka je instalirana zasebno od projekta. U PowerShell-u se može koristiti sledeća postavka.

```powershell
npm.cmd install --prefix build-browser --ignore-scripts --no-audit --no-fund playwright-core@1.66.1
$env:NODE_PATH = (Resolve-Path build-browser/node_modules).Path
node tests/dashboard.cjs dashboard/index.html
```

## Git i ograničenja

Proverene su udaljene reference. Main `81ed36d` ima samo .gitignore i AGENTS.md. Vrhovi su `setup/project-structure` 174a8f8, `sofija/optimizacija` c8fb1f4 (PR #1), `nina-monte-carlo` fcff471 i `milica/integracija` a99c17d (PR #2). Svi su u istoriji izdanja. `milica/advanced-monte-carlo` 616b60d ima isto stablo kao integrisani ff5d377. Provereni su vrhovi PR referenci, bez zaključka o stanju odobrenja. Staro lokalno ime sa kosom crtom nije aktuelna udaljena Ninina grana. Istorija i autorstvo nisu prepisani. [Predlog PR-a](PR_FINAL.md) ostaje nacrt.

Za [demonstraciju](DEMO.md) koristiti ceo lokalni paket. Git ne sadrži mapu, snimke ni generisanu stranicu. Kopija uputstva data/README.md zadržana je lokalno, a za novi checkout važi [docs/PODACI.md](PODACI.md). Na drugom računaru i projektoru prikaz još nije proveren. Rezultati se odnose na jedan računar i sintetičku potražnju. Za pun simulator nije dokazano optimalno rešenje nad svim permutacijama.
