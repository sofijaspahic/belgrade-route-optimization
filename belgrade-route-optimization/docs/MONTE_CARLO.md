# Stohastički model i osnovni Monte Karlo

Autor: Nina Kaljević. Generator scenarija, sekvencijalni i OpenMP runner, osnovna
statistika i program koji povezuje module tima.

## 1. Tok jednog scenarija

```
u ∈ [0,1]^9  ->  ulazi (stope, brzine, poseta)  ->  bg::run_belgrade(mreža, config)
   ->  kašnjenja po deonici  ->  matrica vremena  ->  statistika, rizik, redosled
```

Dva izvora slučajnosti su odvojena:

| Izvor | Seed | Šta određuje |
|---|---|---|
| ulazi scenarija | `input_seed` + ID | 9 uniformnih brojeva: nivo potražnje, stope, srednje brzine, poseta |
| simulator | `simulation.seed` + ID | trenuci dolazaka, izbor ruta, brzina pojedinačnog učesnika |

Scenario `i` zavisi samo od seeda i svog ID-a. Zato je isti na bilo kom broju niti, a
serija od 280 scenarija samo produžava seriju od 100.

## 2. Raspodele

**Sve vrednosti su sintetičke pretpostavke, nisu izmerene u Beogradu.** Menjaju se u
YAML-u, u sekciji `monte_carlo.distributions`.

| Veličina | Raspodela | Parametri | Zašto |
|---|---|---|---|
| nivo potražnje | diskretna | niska 0,25 (×0,65), srednja 0,50 (×1), visoka 0,25 (×1,6) | množioci su isti kao `low` i `heavy` u simulatoru; zajednički nivo povezuje sve vrste učesnika |
| stopa pešaka | lognormalni faktor | CV 0,20, granice [0,5; 2] | stopa mora da bude pozitivna, a odstupanja su multiplikativna |
| stopa automobila i bicikala | lognormalni faktor, posebno za svaku vrstu | CV 0,15, granice [0,5; 2] | isto |
| srednja brzina pešaka i turista | lognormalni faktor, posebno za svaku grupu | CV 0,05, granice [0,85; 1,15] | razlika između grupa i dana |
| srednja brzina automobila i bicikala | isto | CV 0,05, granice [0,85; 1,15] | isto |
| trajanje posete | lognormalni faktor | CV 0,30, granice [0,5; 2] | pozitivno i asimetrično |

Svaki faktor pre odsecanja ima očekivanje 1, pa vrednosti u YAML-u ostaju srednje
vrednosti. Odsecanje se radi skaliranjem `u` na dozvoljeni deo raspodele. Obično
`clamp` bi nagomilalo scenarije tačno na granici.

### Poasonov proces se uzorkuje jednom

Broj dolazaka Poisson(λT) i eksponencijalni razmaci sa stopom λ opisuju **isti** proces.
Simulator već izvlači eksponencijalne razmake. Zato generator zadaje samo stopu λ i ne
izvlači ni broj dolazaka ni razmake.

Simulator pravi unapred zadat broj učesnika. Kada je taj broj blizu λT, on odseca
Poasonov rep. Generator zato postavlja broj na λT + 6√(λT) + 10, pa broj onih koji
stignu do kraja određuje samo stopa. Test meri srednju vrednost i varijansu broja
dolazaka u 200 pokretanja: obe odgovaraju λT.

### Brzine se ne uzorkuju dva puta

Generator izvlači **srednju** brzinu scenarija, a simulator brzinu **pojedinca** oko te
sredine. To su dva nivoa hijerarhijskog modela, a ne ista veličina.

## 3. Matrica troškova

- Red i kolona prate redosled iz kataloga znamenitosti, isti u svakom scenariju.
- Jedinica je sekunda, kolona `estimated_s`. Matrica je usmerena.
- Nedostupna ruta ima `found=0` u CSV-u i `+∞` u memoriji. Statistika je broji u koloni
  `missing` i ne ulazi u prosek. Prosek je tada uslovan na dostupnost.
- Fajl piše postojeći `bg::write_attraction_matrix`, a čita ga Sofijin
  `hpc::load_scenarios`. Matrica u memoriji je zato ista kao ona koju vidi optimizator.
- Kašnjenja se uzimaju iz memorije (`collect_delays`). Sa `save_snapshots: true` upisuje
  se i `congestion_snapshots.csv`; test proverava da daje ista kašnjenja.

## 4. Statistika

Sredina, uzoračka varijansa (deljenje sa N−1), SD, medijana, percentili 5, 25, 75 i 95 i
95% interval sredine po Studentovoj raspodeli. `risk_metrics.cpp` i `optimizer.cpp` dele
sa N, pa se SD neznatno razlikuje.

## 5. Paralelizacija

- `run_sequential` je obična petlja. `run_openmp` podrazumevano koristi
  `dynamic, 1` zbog promenljivog trajanja scenarija. Profilisanje iz Taska 3
  omogućava i `static` i `guided`. Za jednu nit poziva se sekvencijalna grana.
- Mreža se učita jednom i deli samo za čitanje. Svaki scenario ima svoje stanje, seed i
  izlazne fajlove.
- U oba režima petlje unutar simulatora rade na jednoj niti. Bez toga bi N spoljašnjih
  niti otvorilo još po N unutrašnjih, a i sekvencijalna referenca bi bila paralelna.
- Izuzetak iz scenarija se čuva i prijavljuje posle petlje, jer ne sme da izađe iz
  OpenMP regiona.
- MSVC podrazumevano podržava OpenMP 2.0, pa se tamo koristi `omp_set_nested`.

## 6. Interfejs za Milicu i Sofiju

```cpp
#include "monte_carlo.hpp"

auto experiment = hpc::load_experiment(cm::YamlNode::load_file(path), root);
bg::BelgradeNetwork network;
network.load(experiment.base.data_dir, experiment.base.network_options);

// Milica: sopstvene tačke u [0,1]^9, na primer antitetički par
auto pair = hpc::plain_scenarios(2, 12345, 5001);
for (std::size_t k = 0; k < hpc::kDimensions; ++k)
    pair[1].uniforms[k] = 1 - pair[0].uniforms[k];
auto results = hpc::run_monte_carlo(network, experiment, pair, {"results/outputs/par"}, 2);

// Sofija: matrice u memoriji, ili CSV fajlovi iz <output>/train/matrices
auto matrices = hpc::matrices_of(results);
```

`ScenarioResult` sadrži ID, seed, uniformne brojeve, ulaze, imena mesta, matricu, broj
nedostupnih ruta i vreme izvršavanja. Značenje svake koordinate je u `hpc::Coordinate`.
Svi faktori rastu sa `u`, što je potrebno za antitetičko uzorkovanje i stratifikaciju.
Seedovi simulatora u jednoj seriji moraju da budu različiti, jer imenuju fajlove.

Zajedničko izvršavanje i poređenje sa samostalnim optimizatorom proverava test `integrated_route`.

## 7. Pokretanje

**Integracija.** Ova grana sadrži Sofijin optimizator, simulator,
`BelgradeConfig::collect_delays`, `BelgradeResult::observed_delays` i
`walking_speed_mps` u `RouteRequest` i `TouristItineraryConfig`, kao i
`src/belgrade/attraction_matrix.cpp` i `attraction_matrix.hpp`.
CMake gradi `run_monte_carlo` i `test_monte_carlo` direktno. Za test modula dovoljna je mreža iz `tests/data`. Za oglede
na Beogradu potrebni su lokalna mapa i katalog u `data/belgrade`.
Na Windowsu [0_INTEGRACIJA.bat](../0_INTEGRACIJA.bat) gradi programe u `build-integration/`.

Stariji `2_MERENJE_UBRZANJA.bat` i `3_MONTE_CARLO_TURA.bat` očekuju već prevedene programe u `bin/`.
Iz izvornog koda:

```bash
cmake -S . -B build -DWITH_VIEWER=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
build/run_monte_carlo configs/hpc/monte_carlo_ture.yaml --root . --threads 4
python tools/plot_monte_carlo.py results/outputs/monte_carlo_ture
```

Uz Visual Studio program je u `build\Release\`.

| Izlaz u `results/outputs/<ime>/` | Sadržaj |
|---|---|
| `train/matrices/seed_*.csv` | jedna matrica po scenariju |
| `train/scenarios.csv` | ID, seed, ulazi, uniformni brojevi, vreme izvršavanja |
| `train/leg_statistics.csv` | statistika za svaku usmerenu deonicu |
| `train/route_totals.csv`, `train/convergence.csv` | ukupna vremena i konvergencija |
| `benchmark.csv` | vreme, ubrzanje i efikasnost po broju niti |
| `evaluation.csv` | provera oba redosleda u punom simulatoru |

## 8. Rezultati

`configs/hpc/monte_carlo_ture.yaml`, 280 scenarija za izbor (seedovi 1001–1280) i 30 novih
za proveru (seedovi 2001–2030, drugi `input_seed`). Vremena su bez poseta.

| Ukupno vreme iz matrica [s] | sredina | 95% interval | SD | medijana | 95. percentil |
|---|---:|---:|---:|---:|---:|
| početni redosled | 8.099,9 | 8.051,0–8.148,7 | 415,5 | 8.090,0 | 8.803,5 |
| izabrani redosled | 5.712,1 | 5.677,8–5.746,4 | 291,9 | 5.703,8 | 6.203,4 |

Izabrani redosled: Trg republike → Kalemegdan → Skadarlija → Tašmajdan → Muzej Nikole
Tesle → Slavija → Hram Svetog Save. Isti je za λ = 0, 0,5, 1 i 2. Za rok od 6.000 s iz
matrica sledi P(T > rok) = 0,164 i CVaR95 = 6.325,5 s. Nijedna ruta nije bila nedostupna.

![Raspodela ukupnog vremena](../results/figures/monte_carlo_ture_distribution.png)

![Konvergencija](../results/figures/monte_carlo_ture_convergence.png)

![Ulazi](../results/figures/monte_carlo_ture_inputs.png)

**Provera u punom simulatoru.** Oba redosleda imaju iste ulaze i seedove, pa su razlike
uparene. Sve ture su završene (180 od 180 za oba redosleda).

| 30 novih scenarija [s] | simulator | matrice istih scenarija |
|---|---:|---:|
| početni redosled | 8.451,8 | 8.103,0 |
| izabrani redosled | 5.777,9 | 5.741,5 |

Ušteda u simulatoru je 2.674,0 s, 95% interval 2.612,6–2.735,3 s. Izabrani redosled je
brži u svih 30 scenarija.

### Šta zaista pravi varijansu

| Izabrani redosled, 280 scenarija | sredina [s] | SD [s] |
|---|---:|---:|
| hod bez zastoja (zavisi samo od izvučene brzine turista) | 5.705,8 | 291,5 |
| kašnjenje iz simulacije | 6,3 | 7,6 |

**Oko 99,8% varijanse dolazi od pretpostavljene brzine hoda, a ne od gužve.** Prosečno
kašnjenje je skoro isto za nisku i visoku potražnju (6,0 i 6,6 s). Posledice:

- SD i verovatnoća kašnjenja opisuju pretpostavku CV = 0,05, a ne saobraćaj u Beogradu.
  U radu to treba jasno napisati.
- Brzina skalira sve rute približno jednako, pa λ ne menja izabrani redosled.
- `u_tourist_speed` je prirodna koordinata za Milicinu stratifikaciju, a hod bez
  zastoja za kontrolnu promenljivu.
- Sa `walking_speed: {cv: 0}` ostaje samo uticaj potražnje i simulatora.

## 9. Ubrzanje

`configs/hpc/monte_carlo_benchmark.yaml`: 32 scenarija, medijana tri ponavljanja, uz
zagrevanje. Mereno na virtuelnoj mašini sa **2 logička procesora** (Intel Xeon 2,8 GHz).
Referenca je sekvencijalni runner.

| Niti | vreme [s] | najmanje–najveće [s] | ubrzanje | efikasnost |
|---:|---:|---:|---:|---:|
| 1 | 302,2 | 301,5–314,6 | 1 | 100% |
| 2 | 186,1 | 181,3–219,1 | 1,62 | 81% |
| 4 | 182,9 | 177,7–199,8 | 1,65 | 41% |
| 8 | 247,9 | 205,7–258,7 | 1,22 | 15% |

![Ubrzanje](../results/figures/monte_carlo_benchmark_speedup.png)

Sve četiri postavke daju potpuno iste matrice. Ova mašina ima dva procesora, pa merenja
za 4 i 8 niti pokazuju samo šta se dešava kada niti ima previše. Za rad treba pokrenuti
`2_MERENJE_UBRZANJA.bat` na računaru sa bar 8 jezgara i zameniti tabelu.

## 10. Provere

- 12 od 12 CTest grupa, uključujući novu `monte_carlo`. Testovi novog modula rade na maloj
  sintetičkoj mreži i ne traže mapu.
- Isti scenario pokrenut postojećim komandama `crowdless belgrade` i `crowdless matrix`
  daje bajt-identičan `congestion_snapshots.csv` i matricu koja se razlikuje najviše
  0,00003 s, zbog zaokruživanja u CSV-u (2 scenarija, puna mapa).
- ThreadSanitizer nad 4 niti sa zajedničkom mrežom i AddressSanitizer/UBSan nad testovima
  ne prijavljuju greške.
- Windows programi iz `bin/` prolaze testove kroz Wine. Nisu pokrenuti na pravom Windowsu,
  a projekat sa ovim izmenama nije preveden u Visual Studiju.

## 11. Ograničenja

- Matrica koristi najbolji put uz poznatu gužvu tog scenarija, a turista u simulatoru ide
  najkraćim putem. Deonica kojom u simulaciji niko nije prošao ima kašnjenje 0, čak i ako
  je na njoj semafor. Matrice su u proseku ispod simulatora: 349 s (4,1%) za početni
  redosled i 36 s za izabrani. Navedena dva razloga su verovatno objašnjenje, ali njihov
  udeo nije posebno meren.
- Matrica ne zna doba dana kada turista stiže na deonicu.
- Trajanje posete utiče na simulator, ali ne i na matricu.
- Potražnja u ovom ogledu je mala (oko 12 pešaka u minuti u krugu od 2 km). Za jači uticaj
  gužve treba stope iz `central_train.yaml`, uz znatno duže izvršavanje.
