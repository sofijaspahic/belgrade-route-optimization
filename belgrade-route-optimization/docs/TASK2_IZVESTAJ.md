# Task 2 | Adaptivni broj Monte Karlo simulacija

Istorijski presek razvoja i provera. Završna poređenja pilota i pogodaka nalaze se u [Tasku 4](TASK4_IZVESTAJ.md).

27.12.2026. · FineTech · lokalna grana `milica/integracija` · osnova `59f5267`

**Na malom ogledu adaptivni postupak potrošio je 121 poziv umesto 192 i dostigao zadatu poluširinu u 2 od 6 pokušaja. Fiksni postupak dostigao ju je u svih 6.** Uz pilot od osam poziva procena varijanse može biti veoma nestabilna. Ovaj ogled proverava rad sistema. Za procenu uštede pri uporedivoj preciznosti potrebna su dodatna merenja.

## Kako je određen N

Isti generator sa devet stohastičkih ulaza i isti simulator izvršavaju svaku fazu. Pilot daje procene varijansi. Na osnovu njih jednom se bira veličina nezavisnog glavnog uzorka. U glavnu procenu ulaze samo novi scenariji. Trošak obuhvata obe faze. Promašaj se beleži bez naknadnog produžavanja.

Neka je z = 1,96 za nominalnih 95%, a ε dozvoljena poluširina za procenu očekivanog trajanja. Koristimo uzoračke varijanse jedinica i sledeće izraze.

| Metoda | Procena V = Var(μ̂) | Traženi broj glavnih poziva |
|---|---|---|
| Obična | s²/N | ⌈z²s²/ε²⌉ |
| Antitetička | s²_Z/M za M proseka parova Zᵢ = (Xᵢ + Xᵢ*)/2 | 2⌈z²s²_Z/ε²⌉ |
| Stratifikovana | Σ Wₕ²sₕ²/nₕ | Početno ⌈z²Σ Wₕsₕ²/ε²⌉, zatim najmanji validan N uz z√V ≤ ε po celobrojnom planu |

Glavni uzorak je ograničen odozdo zahtevom metode i konfiguracije, odozgo sa N_max − N_pilot. Parovi ostaju celi. Svaki stratum dobija najmanje dva ishoda. Pilot sa nultom varijansom pokreće minimum uz upozorenje. Nevalidna varijansa odbija se. Ako pilot sadrži nezavršene ture, glavni uzorak se preskače. Ako se to dogodi u glavnom uzorku, procene koje zavise od trajanja ostaju prazne. Obe faze evidentiraju nezavršenost.

Po završetku računamo novi V, SE = √V, interval μ̂ ± z·SE i pogodak z·SE ≤ ε. Varijansa trajanja u raspodeli scenarija i varijansa procene sredine su zasebne kolone. N se bira samo prema sredini. [Metodologija](ISTRAZIVANJE.md) opisuje raspodelu seedova, polja CSV-a, računanje vremena i pravila za nepotpune serije.

## Build i testovi

Release, CMake, Ninja i MinGW, sa isključenim prikazivačem. Kompletan build je uspeo. CTest je završio **19/19** testova za 33,66 s, uključujući testove sa lokalnim mapama.

| Test | Rezultat |
|---|---|
| A | s = 100 s, ε = 10 s daje zahtev 385. Uz pilot 20 i ukupni limit 280 izvršava se 260 glavnih poziva i postavlja oznaka ograničenja. |
| B | s_Z = 50 s, ε = 10 s daje 97 parova, odnosno 194 poziva. Granice 21 i 259 postaju 22 i 258. |
| C | Za ε = 5 s aproksimacija daje 70. Stvarni minimum je 71. Test proverava sve validne manje N. |
| D | Prošli su nulta, negativna i nedostupna varijansa, nevažeće ε i poverenje, premali pilot, nepotpun par, nedovoljna alokacija, limit, promašaj i provere repa. Mreža sa horizontom od 120 s potvrdila je statuse nepotpunog pilota i fiksnog uzorka. |
| E | Proverena je ponovljivost i disjunktnost 36 ulaznih tokova i njihovih opsega od po 280 internih seedova za tri replikacije, tri metode i četiri faze. |
| F | Po 1.000 nezavisnih replikacija za X = U² po metodi. Rezultati su ispod. |
| G | Sintetička mreža, 1 i 2 niti. Poklapaju se statistike pilota, izbor N, scenariji, turisti, matrice, intervali i statusi. Iz poređenja su izuzeti vreme i broj niti. |
| H | Svih 17 ranijih testova prolazi, uključujući statistiku, antitetičke parove, stratifikaciju, rizik, optimizator i integraciju ture. |

**Ispravka u testu C.** Za W = (0,25, 0,50, 0,25), varijanse (100, 400, 900) s² i alokaciju (20, 40, 20), zbir je 0,25²·100/20 + 0,50²·400/40 + 0,25²·900/20 = 0,3125 + 2,5 + 2,8125 = **5,625 s²**. U zadatku je navedeno 4,6875 s². Poluširina pri N = 80 je 4,64855 s. Pri N = 70 alokacija (18, 35, 17) daje 5,00211 s. Pri N = 71 alokacija (18, 35, 18) daje 4,93101 s.

## Analitička validacija

U je uniformna koordinata potražnje na [0, 1], pa je E[U²] = 1/3. Test koristi isti generator, plan i statistiku kao gradski ogled. Master seed 4201, pilot 20, minimalni glavni uzorak 20, ukupan limit 180, ε = 0,06 u jedinicama X. Znak ± označava jednu Monte Karlo standardnu grešku kroz replikacije. Za procente je greška izražena u procentnim poenima.

| Metoda | Pristrasnost ± SE | RMSE | Prosek traženog N | Prosek glavnog N | Prosek ukupnog N | Pokrivenost | Ciljna poluširina |
|---|---:|---:|---:|---:|---:|---:|---:|
| Obična | −0,000514 ± 0,001007 | 0,03182 | 95,990 | 95,963 | 115,963 | 94,1% ± 0,75 | 54,1% ± 1,58 |
| Antitetička | +0,001148 ± 0,000754 | 0,02385 | 12,754 | 20,088 | 40,088 | 90,5% ± 0,93 | 97,2% ± 0,52 |
| Stratifikovana | −0,000644 ± 0,000827 | 0,02615 | 16,190 | 20,493 | 40,493 | 92,5% ± 0,83 | 84,6% ± 1,14 |

Interval može biti uzak i promašiti 1/3. To je posebno vidljivo kod antitetičke metode. Minimum od 20 poziva znači samo deset nezavisnih parova. Normalna aproksimacija sa procenjenom varijansom tada može imati pokrivenost ispod nominalnih 95%. Test proverava da apsolutna empirijska pristrasnost ne premašuje pet svojih standardnih grešaka. Pokrivenost i pogoci mere se odvojeno. Poznato očekivanje postoji samo u ovoj proveri. Fiksni gradski uzorak je takođe slučajan, pa za grad ne prijavljujemo RMSE prema njemu.

## Proba na Beogradu

Pešačka tura ide od Trga republike preko Skadarlije, Tašmajdana i Muzeja Nikole Tesle do Slavije. Meri se prosečno vreme kretanja sa čekanjem za šest turista, bez trajanja poseta. Rok je 3000 s. Obe probe imaju četiri niti, nominalnih 95%, sintetičku potražnju i isti posao sa matricama. Sve ture su završene. Broj poziva i vremena za adaptivnu politiku uključuju pilot.

### Kratka provera sa jednakim budžetom

`adaptive_smoke.yaml`, seed 2811, jedna replikacija, pilot i minimum po 6, limit i fiksni N po 16, ε = 120 s, uključena opcija `-Matched`. Svaka dodatna kontrola dobila je nezavisan skup veličine ukupnog adaptivnog budžeta. Sve poluširine su u sekundama.

| Metoda | Fiksna | Zahtev za glavni N | Pilot + glavni | Prognoza | Ostvarena | Pogodak | Kontrola sa istim brojem poziva | Ušteda vremena |
|---|---:|---:|---:|---:|---:|---|---:|---:|
| Obična | 74,88 | 14 | 6 + 10 | 141,61 | 106,91 | da | 100,82 | −3,35% |
| Antitetička | 68,42 | 2 | 6 + 6 | 42,61 | 129,24 | ne | 22,48 | 11,71% |
| Stratifikovana | 82,65 | 6 | 6 + 6 | 66,63 | 52,29 | da | 103,96 | 6,61% |

Običan MC je dostigao cilj uprkos limitu i utrošio 5,52 s prema fiksnih 5,34 s. Kod antitetičke metode primenjen je minimum. Njena prognoza iz tri pilot para bila je previše optimistična. Ukupno 128 poziva sa kontrolama. Rezultati su u `results/outputs/adaptive_smoke_20261227_124340_062/`.

### Mali ogled sa šest kombinacija

`adaptive_small.yaml`, seed 2812, dve replikacije, pilot i minimum po 8, limit i fiksni N po 32, ε = 80 s. Kolone prikazuju aritmetičke proseke po replikaciji, osim broja pogodaka i uzoračke varijanse između dve procene sredine.

| Metoda | Politika | Pozivi | Vreme (s) | Sredina (s) | SE (s) | Poluširina (s) | Pogoci | Varijansa između replikacija (s²) |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Obična | fiksna | 32 | 6,124 | 3056,59 | 26,77 | 52,47 | 2/2 | 517,95 |
| Obična | adaptivna | 22,5 | 4,651 | 3087,96 | 55,20 | 108,20 | 1/2 | 1854,60 |
| Antitetička | fiksna | 32 | 6,770 | 3060,58 | 12,96 | 25,40 | 2/2 | 798,86 |
| Antitetička | adaptivna | 21 | 4,641 | 3042,96 | 38,52 | 75,51 | 1/2 | 0,000234 |
| Stratifikovana | fiksna | 32 | 6,673 | 3080,71 | 34,59 | 67,79 | 2/2 | 135,04 |
| Stratifikovana | adaptivna | 17 | 3,864 | 3128,99 | 56,69 | 111,11 | 0/2 | 2724,68 |

| Metoda | Glavni N u dve replikacije | Ušteda poziva | Ušteda vremena | Ubrzanje |
|---|---|---:|---:|---:|
| Obična | 16 i 13 | 29,69% | 24,05% | 1,32× |
| Antitetička | 8 i 18 | 34,38% | 31,44% | 1,46× |
| Stratifikovana | 8 i 10 | 46,88% | 42,10% | 1,73× |

Zbir merenih vremena je 26,31 s adaptivno i 39,13 s fiksno. Nijedan adaptivni plan nije dostigao limit. Sva četiri promašaja dogodila su se iako je pilot predvideo dovoljnu preciznost. Na primer, stratifikovani pilot ima po dva scenarija u spoljnim stratumima. U prvom pokušaju predvideo je 74,83 s, a ostvareno je 116,72 s. Dve replikacije daju samo jedan stepen slobode za varijansu između procena. Bliskost dve sredine kod antitetičke metode zato ima malu dokaznu vrednost.

### Rizik u malom ogledu

Proseci procena po replikacijama. Prekoračenje je bezuslovno E[max(X − 3000, 0)]. U svim redovima procenjena nezavršenost je nula.

| Metoda | Politika | Kašnjenje scenarija | Kašnjenje osobe | Prekoračenje (s) | VaR95 (s) | CVaR95 (s) | Ishodi u repu po replikaciji |
|---|---|---:|---:|---:|---:|---:|---:|
| Obična | fiksna | 64,06% | 56,77% | 89,66 | 3326,77 | 3365,14 | 2 |
| Obična | adaptivna | 68,27% | 63,02% | 131,29 | 3464,83 | 3464,83 | 1 |
| Antitetička | fiksna | 59,38% | 57,29% | 100,84 | 3326,17 | 3371,49 | 2 |
| Antitetička | adaptivna | 59,72% | 52,78% | 88,85 | 3339,42 | 3339,42 | 1 |
| Stratifikovana | fiksna | 64,06% | 56,77% | 120,07 | 3435,42 | 3511,73 | 2 |
| Stratifikovana | adaptivna | 73,33% | 66,60% | 137,47 | 3372,90 | 3372,90 | 1 |

Masa repa je 0,05. U svakoj adaptivnoj replikaciji ceo CVaR95 potiče od dela jednog scenarija. Zato je jednak maksimumu. Čak i fiksni N koristi samo dva ishoda za rep. Razlike ne pokazuju pouzdan smer promene rizika.

Mali ogled ima 313 poziva u `results/outputs/adaptive_small_20261227_124542_481/`. Za obe probe dodatno su provereni ponderisane sredine iz sirovih redova, broj zapisa turista, prisustvo matrica, zbir vremena, masa repa i status cilja. Među 30 ulaznih seedova faza i 441 internim seedom nije bilo ponavljanja.

## Dodati i izmenjeni fajlovi

| Fajlovi | Promena |
|---|---|
| `src/hpc/adaptive_sampling.hpp`, `src/hpc/adaptive_sampling.cpp` | Novi planer, provera budžeta, kritična vrednost, odluka o pogotku i podela seedova. |
| `src/hpc/adaptive_mc.cpp` | Novi program za pilot, nezavisne uzorke, merenje i CSV izveštavanje. |
| `src/hpc/experiment_io.hpp`, `src/hpc/compare_mc.cpp` | Zajedničke funkcije za ulaz, izvršavanje i sirove zapise izdvojene iz postojećeg programa. |
| `src/hpc/stratified.hpp`, `src/hpc/stratified.cpp` | Jedna funkcija za varijansu plana i estimatora. Nivo poverenja se bira uz stari podrazumevani množilac. |
| `src/hpc/risk_metrics.hpp`, `src/hpc/risk_metrics.cpp` | Dodati broj i masa ishoda u integraciji CVaR95. |
| `configs/hpc/adaptive_smoke.yaml`, `configs/hpc/adaptive_small.yaml`, `configs/hpc/adaptive_final.yaml` | Tri nove konfiguracije. |
| `9_ADAPTIVNO_UZORKOVANJE.bat`, `POKRENI_ADAPTIVNO_UZORKOVANJE.ps1` | Nova pokretanja sa različitim izlaznim folderima. BAT pokreće samo kratku proveru. |
| `CMakeLists.txt`, `tests/test_adaptive_sampling.cpp`, `tests/adaptive_threads.cmake` | Build i dva nova testa. |
| `docs/ISTRAZIVANJE.md`, `docs/INTEGRACIJA.md`, `docs/dnevnik.md`, `results/eksperimenti.md`, `docs/TASK2_IZVESTAJ.md` | Metodologija, pokretanje, evidencija i ovaj izveštaj. |

## Reprodukcija u PowerShell-u

Iz korena repozitorijuma, uz CMake, lokalni CLion sa MinGW i Ninja alatima i [podatke Beograda](PODACI.md) za gradske oglede. Analitički test i sintetička mreža rade bez gradske mape.

```powershell
$env:Path = "$env:LOCALAPPDATA\Programs\CLion\bin\mingw\bin;$env:LOCALAPPDATA\Programs\CLion\bin\ninja\win\x64;$env:Path"
cmake -S . -B build-integration -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
cmake --build build-integration --parallel 4
ctest --test-dir build-integration --output-on-failure
& ./build-integration/test_adaptive_sampling.exe
& ./POKRENI_ADAPTIVNO_UZORKOVANJE.ps1 -Mode smoke -Threads 4 -Matched
& ./POKRENI_ADAPTIVNO_UZORKOVANJE.ps1 -Mode small -Threads 4
```

Za ponovljeni ogled koristiti sačuvani `config.yaml` i nov izlazni direktorijum. Primer za direktan poziv programa sa standardnom malom konfiguracijom i četiri niti je `./build-integration/adaptive_mc.exe configs/hpc/adaptive_small.yaml results/outputs/adaptive_small_repeat 4`. Rezultati su lokalni. Vreme zavisi od računara i trenutnog opterećenja.

## Spremnost za naredni zadatak

Implementacija je spremna za profilisanje i planiranje većeg merenja. Simulator, raspored OpenMP poslova, stohastički model i algoritmi optimizacije nisu menjani. Konačna konfiguracija je pripremljena sa pilotom 20, minimumom 20, ukupnim limitom i fiksnim N od 280, ε = 30 s i pet replikacija. Time ostaje najviše 260 glavnih poziva po adaptivnoj replikaciji. Izbor je početni predlog. Pre većeg ogleda treba proceniti trošak matrica, broj ponavljanja i stabilnost pilota. Pet ponavljanja omogućava korake od 20 procentnih poena u učestalosti pogodaka.

Završni ogled nije pokrenut. Nakon odobrenja jedna konfiguracija može se pokrenuti komandom `./POKRENI_ADAPTIVNO_UZORKOVANJE.ps1 -Mode final -Threads 4 -Replications 5 -Epsilon 30 -MasterSeed 2813`. Za nezavisne serije sa ε od 10, 20 ili 60 s koristiti druge master seedove.
