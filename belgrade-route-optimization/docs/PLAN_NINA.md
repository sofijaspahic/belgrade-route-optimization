# CrowdLess Belgrade — Nina
## Stohastičko modelovanje i osnovni Monte Carlo (nova podela)

**Cilj:** generisati ponovljive stohastičke scenarije saobraćaja i proceniti distribuciju troškova putovanja između znamenitosti, uz paralelno izvršavanje eksperimenata.

## 1. Stohastički model
- [x] Odrediti osnovne scenarije potražnje (niska, srednja, visoka).
- [x] Definisati slučajne ulazne parametre: intenzitet dolazaka pešaka, vozila i biciklista, željene brzine, eventualno dužinu posete.
- [x] Odabrati raspodele i obrazložiti parametre. Poisson za broj dolazaka u intervalu i eksponencijalna za međudolaske predstavljaju isti homogeni Poissonov proces; ne uzorkovati ih dodatno i nezavisno.
- [x] Obezbediti fizički smislene granice i dokumentovati sintetičke pretpostavke.
- [x] Odvojiti slučajnost ulaznih parametara od interne slučajnosti simulatora; izbeći duplo uzorkovanje istih veličina.

## 2. Klasični Monte Carlo
- [x] Implementirati generator scenarija i funkciju za izvršavanje jedne iteracije.
- [x] Za svaku iteraciju generisati konfiguraciju i deterministički seed.
- [x] Koristiti postojeći headless simulator, congestion_snapshots.csv i matrix za dobijanje procenjenih troškova deonica između atrakcija.
- [x] Sačuvati pojedinačne usmerene matrice vremena, a ne samo prosečnu matricu.
- [x] Obeležiti nedostupne rute; ne zamenjivati ih nulom.
- [x] Odvojiti scenarije za optimizaciju od novih scenarija za završnu evaluaciju.
- [x] Izračunati sredinu, uzoračku varijansu, standardnu devijaciju, medijanu, percentile i osnovni 95% interval poverenja sredine.
- [x] Prikazati konvergenciju klasičnog Monte Carla za rastući broj iteracija.

## 3. Paralelizacija
- [x] Implementirati sekvencijalni i spoljašnji OpenMP runner za nezavisne iteracije.
- [x] Učitati nepromenljivu mrežu jednom (postojeći run_belgrade(network, config)), proveriti bezbednost deljenja.
- [x] Svakoj iteraciji dodeliti zasebno stanje, seed i izlaznu putanju.
- [x] U spoljašnjem paralelnom režimu ograničiti unutrašnji paralelizam da nema oversubscription-a.
- [ ] Porediti 1, 2, 4, 8 niti prema hardveru: vreme, ubrzanje, efikasnost. *(Radi i izmereno je na 2 procesora; ponoviti na računaru sa bar 8 jezgara.)*
- [x] Proveriti jednakost rezultata za iste scenarije i seed-ove.
- [x] Dokumentovati implementaciju i rezultate.

## 4. Zajednički interfejs
Dogovoriti sa Milicom i Sofijom pre implementacije: *(implementirano kao predlog, dogovor još nije potvrđen)*
- Generator scenarija iz vektora uniformnih brojeva u [0,1] i zasebnog internog seed-a.
- Izvršavanje jednog scenarija vraća njegov ID, seed, ulazne parametre, matricu troškova i vreme izvršavanja.
- Sve matrice imaju identičan redosled atrakcija, jedinicu sekunde i eksplicitnu oznaku nedostupnosti.
- Milica koristi ovaj interfejs za napredne metode uzorkovanja; Sofija koristi matrice i procenu rizika za optimizaciju.
- Matrice dobijene iz agregiranih troškova predstavljaju aproksimaciju, a najbolje itinerare treba proveriti punim simulatorom.

## 5. Fajlovi
- src/hpc/scenario_generator.cpp, scenario_generator.hpp
- src/hpc/monte_carlo.cpp, monte_carlo.hpp
- src/hpc/parallel_runner.cpp, parallel_runner.hpp
- src/hpc/statistics.cpp, statistics.hpp
- tools/plot_monte_carlo.py

## 6. Kriterijumi završetka
- [x] Sekvencijalni i paralelni Monte Carlo rade i daju konzistentne rezultate.
- [x] Matrice i metapodaci su dostupni za svaki scenario.
- [x] Raspodele, osnovna statistika i konvergencija su dokumentovane.
- [ ] Benchmark i grafikoni su spremni. *(Grafikoni jesu; benchmark čeka merenje na pravom računaru.)*
- [x] Moduli se integrišu bez menjanja drugih algoritama.

## 7. Plan rada
| Dan | Zadatak |
|---|---|
| 1 | Model, raspodele, zajednički interfejs |
| 2–3 | Generator i sekvencijalni Monte Carlo |
| 4 | OpenMP runner i testovi |
| 5 | Integracija sa Milicom i Sofijom |
| 6–7 | Eksperimenti, statistika, benchmark i grafikoni |
| 8 | Dokumentacija i odbrana |

**Procena:** 25–30 sati, uz postojeći simulator. Ne implementirati Milicine napredne metode smanjenja varijanse niti Sofijin optimizator.
