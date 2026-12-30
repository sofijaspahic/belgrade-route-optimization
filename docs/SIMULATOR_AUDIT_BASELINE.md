# Smart Belgrade — baseline pre validacije

Datum: 2026-12-06

## Autoritativna verzija

Audit je pokrenut nad raspakovanim završnim projektom
`outputs/Smart_Belgrade_Full_City_Simulator/Smart_Belgrade_Full_City`.
Starije radne kopije nisu korišćene kao izvor.

`CLAUDE.md` i `AGENTS.md` nisu prisutni u autoritativnom paketu.

## Build i postojeći testovi

- Okruženje: Windows, Visual Studio 2026 Developer PowerShell, MSVC
  19.51.36260, CMake/Ninja, x64 Release.
- Izvršen je `clean` cilj, zatim kompletna ponovna kompilacija 22 objekta/cilja.
- Build je uspeo bez compiler warninga prikazanih u logu.
- CTest: 9/9 grupa PASS.
- Postojeći `crowdless_tests`: 85/85 provera PASS.
- Log: `results/test_results/baseline/clean_build_and_tests.log`.

## Zavisnosti i licence

- RVO2 je uključen sa Apache-2.0 licencom u `third_party/RVO2`.
- OSM, raylib, earcut i font licence navedene su u `THIRD_PARTY_NOTICES.md`.
- raylib je opcion i nije potreban za headless testove.
- Python vizualizacija koristi pakete navedene u `requirements.txt`.

## Početni headless scenario

`belgrade_smoke.yaml`, 30 s simuliranog vremena, `dt=0.25`, seed 7 i četiri
niti završen je sa izlaznim kodom 0. Nije prijavljen prolazak kroz crveno niti
preklapanje vozila. Population brojači zadovoljavaju očuvanje.

Log: `results/test_results/baseline/headless_smoke.log`.

## Potvrđen početni problem

`SB-001` — headless pokretanje ne pravi novi `trajectories.csv`, ali ne uklanja
stari fajl iz istog output direktorijuma. Zbog toga stale putanja može izgledati
kao rezultat upravo završenog headless scenarija. Problem je klasifikovan kao
data-integrity/usability defekt i mora dobiti regresioni test.

Ovaj dokument je baseline snimak pre novih korekcija. Konačni audit i kompletan
spisak defekata biće u `docs/SIMULATOR_AUDIT.md` i `docs/BUG_REPORT.md`.
