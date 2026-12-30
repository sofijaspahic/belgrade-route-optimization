# Smart Belgrade — spremnost za HPC fazu

Datum: 2026-12-07
Status: **spreman za HPC fazu**, uz pretpostavke iz odeljka „Ograničenja koja ostaju”.

Ovaj dokument opisuje šta je popravljeno posle završne dijagnostike
(`Smart_Belgrade_FINAL_DIAGNOSTICS`, odluka CONDITIONAL GO), kako je svaka
popravka proverena i kako se pokreće referentni HPC protokol.

## 1. Rezime

| Problem iz dijagnostike | Stanje | Dokaz |
|---|---|---|
| SB-FINAL-001 gužva ne usporava pešake (BLOCKER) | rešeno: Weidmannova veza brzina–gustina | kampanja na koridoru, testovi D-026…D-028 |
| SB-FINAL-002 Slavija se kači na odsečen čvor (HIGH) | rešeno: uzrok su bile jednosmerne ulice za pešake | sva 4 čvora sada imaju rutu do Hrama (679–695 m), A-016, A-031 |
| SB-FINAL-003 nema preostale distance (HIGH) | rešeno: `distance_remaining_m`, `distance_total_m` | C-031…C-033 |
| SB-FINAL-004 `signal_delay_s` = 0 (HIGH) | rešeno: 0 s → 2.907 s od 2.972 s čekanja | E-021 |
| SB-FINAL-005 „curenje budućnosti” (MEDIUM) | rešeno: `.meta` provenijencija + politika `historical`/`oracle` | B-032…B-036 |
| SB-FINAL-010 Ada Ciganlija (UNVERIFIED) | odluka dokumentovana (odeljak 2.6) | — |

Pored toga pronađeno je i popravljeno šest problema koji nisu bili u izveštaju
(odeljak 3). Najvažniji: YAML mape u jednom redu (`{mean: 1.5, ...}`) su se
tiho ignorisale, i isti seed je davao različit scenario na Windows-u i Linux-u.

Testovi posle izmena:
- C++ unit provere: 98/98 (bilo 85)
- CTest: 9/9
- validacioni paket: 227/227 (bilo 213/213)
- izvršava se i na Linuxu (GCC 13), ne samo na Windows-u (MSVC)

## 2. Popravke iz dijagnostike

### 2.1 Gužva sada usporava pešake (SB-FINAL-001)

**Uzrok.** ORCA samo sprečava sudare. Ivica nije imala širinu trotoara, pa
broj ljudi nije menjao brzinu.

**Model.** Svakog koraka se za svaki fizički segment ulice (oba smera dele
isti segment) računa gustina:

ρ = broj pešaka / (dužina × širina staze)

Željena brzina pešaka se množi faktorom Weidmann (1993):

f(ρ) = 1 − exp(−γ · (1/ρ − 1/ρ_jam)),  γ = 1,913 m⁻², ρ_jam = 5,4 os/m²

Isti faktor ograničava i najveću brzinu u ORCA-i. Bez toga ORCA u gustom
kontra-toku bira brze bočne „bekstvene” brzine i ljudi prolaze kroz gužvu brže
nego što model dozvoljava.

Širine po OSM tipu ulice su **pretpostavke**, ne merenja, i menjaju se u YAML-u:

| tip | širina [m] | tip | širina [m] |
|---|---:|---|---:|
| footway | 2,0 | residential | 3,0 |
| path | 1,5 | tertiary | 4,0 |
| steps | 2,0 | secondary | 5,0 |
| pedestrian (npr. Knez Mihailova) | 8,0 | primary | 6,0 |
| living_street | 4,0 | `*_link` | 2,0 |
| cycleway | 1,5 | ostalo | `default_width_m` (3,0) |

Ostali parametri:
- Kratki OSM segmenti (1–2 m) računaju se kao najmanje 5 m (`minimum_area_length_m`), da jedna osoba ne bi bila „gužva”.
- Iznad ρ_jam faktor ne pada ispod 0,05 (`minimum_speed_factor`), da se prepunjen segment polako prazni umesto da se zaledi.

**Provera: koridor od 600 m, staza 2 m, 3 seed-a**
(`tools/pedestrian_density_campaign.py`, izlaz u `results/density_validation/`):

| potražnja [os/min] | gustina sa modelom [os/m²] | brzina sa modelom [m/s] | brzina bez modela [m/s] |
|---:|---:|---:|---:|
| 30 | 0,16 | 1,313 | 1,316 |
| 60 | 0,30 | 1,286 | 1,297 |
| 120 | 0,66 | 1,134 | 1,265 |
| 180 | 2,17 | 0,701 | 1,180 |
| 240 | 2,96 | 0,509 | 1,082 |
| 360 | 3,49 | 0,382 | 0,933 |

- Brzina monotono pada sa potražnjom.
- Pri maloj gustini model ne menja ništa (30 os/min: 1,313 naspram 1,316).
- Brzine po segmentima prate Weidmannovu krivu (desni grafik u `density_campaign.png`).

Iznad oko 150–200 os/min staza od 2 m je preopterećena (kapacitet je oko 1,2
os/(m·s)), pa poslednja dva reda opisuju preopterećenje.

**Zašto stari test META-003 nije mogao da „prođe”.** On je koristio ulice od
950 m sa 20–140 pešaka. Ponovljen sa novim modelom, daje gustine 0,003, 0,008
i 0,019 os/m². Pri tim gustinama ni stvarni ljudi ne usporavaju, pa je model
tu ispravno neutralan. Test je bio pogrešno postavljen za pitanje koje je
postavljao.

### 2.2 Slavija i jednosmerne ulice (SB-FINAL-002)

**Pravi uzrok.** Svaki jednosmerni segment važio je i za pešake, a OSM
`oneway` važi samo za vozila. Čvorovi na Slaviji leže na kružnom toku
(`junction=roundabout`, dakle jednosmerno), pa pešak odatle nije mogao da
izađe do Hrama.

**Popravka.**
- Za svaki jednosmerni segment kojim smeju pešaci dodaje se pešačka ivica u suprotnom smeru. To je 44.053 ivice.
- Izuzetak su `footway`, `path`, `steps` i `corridor`, gde se `oneway` odnosi na pešake.
- Postojeći ID-jevi ivica (0…1.359.872) **nisu promenjeni**, pa stari `congestion_snapshots.csv` i `closed_edges` i dalje važe. Nove ivice dobijaju ID-jeve posle njih.
- Zatvaranje jednosmerne ulice zatvara i njenu pešačku suprotnu ivicu.
- Stari način rada se vraća sa `belgrade.pedestrians_ignore_oneway: false`.

**Dodatno.**
- Znamenitosti se kače samo na čvorove najveće jako povezane komponente mreže. Za pešake ona pokriva 99,2% čvorova, pa su bilo koje dve znamenitosti međusobno dostupne.
- Isto važi za nasumične početke i ciljeve pozadinskih agenata. Neuspelih šablona ruta u velikom scenariju bilo je 115, sada 0.

**Rezultat.**
- Četiri najbliža čvora Slavije (11–24 m) sada imaju rutu do Hrama Svetog Save dugu 679–695 m.
- Slavija je dodata u `data/belgrade/attractions_tourist.csv` sa koordinatom iz Nominatima (44,802465, 20,465931).

### 2.3 Preostala distanca (SB-FINAL-003)

`tourist_metrics.csv` dobija dve nove kolone na kraju:
- `distance_total_m`: dužina cele planirane rute;
- `distance_remaining_m`: preostala distanca. Računa se kao ostatak tekuće ivice (po stvarnoj poziciji pešaka) plus sve preostale ivice. Za završenu turu je 0, a za turistu koji nije ušao u mrežu jednaka je celoj ruti.

### 2.4 Čekanje na semaforu (SB-FINAL-004)

Vozilo koči do linije pre nego što stigne do provere prelaska, pa oznaka
`red_waiting` nikad nije bila postavljena.

Novo pravilo: vozilo koje stoji na ivici čiji je semafor na kraju crven za
njegov smer čeka na semafor. To pokriva i vozila u koloni iza prvog. Pešak se
računa kada ga crveno svetlo zadrži na ivičnjaku.

Ovo samo deli ukupno čekanje na uzroke i nikad ga ne povećava. Scenario sa
dugim crvenim (`increased_intersection_delay`):
- ranije: 0 s signalnog od 3.006,75 s ukupnog čekanja;
- sada: 2.906,75 s od 2.971,5 s.

Pre uvođenja prenosivih slučajnih brojeva (odeljak 3) ukupno čekanje bilo je
bit-identično originalnom kodu na istoj platformi (2.874,75 s na Linuxu), pa
atribucija ne menja kretanje. Sa novim generatorom isti seed daje malo drugačiju
populaciju, pa i drugačiji zbir.

### 2.5 Trening i evaluacija (SB-FINAL-005)

Uz svaki `congestion_snapshots.csv` sada se piše `congestion_snapshots.csv.meta`
(scenario, seed, trajanje, dt, model gustine). Kad scenario čita troškove gužve:

```yaml
tourist_itinerary:
  congestion_metrics: results/outputs/hpc/central_train/congestion_snapshots.csv
  congestion_input_policy: historical   # podrazumevano
```

- **`historical`.** Ako je ulazni fajl napravljen istim seed-om kao tekući run, simulator **odbija da se pokrene**, jer bi ruta videla tačno onu gužvu na koju će naići.
- **`oracle`.** Isti seed je dozvoljen, kao izričito označena gornja granica (savršena informacija), a `run_summary.json` to beleži.
- **Fajl bez `.meta`** (stari ili sintetički) se prihvata uz upozorenje da provenijencija nije poznata.

Dijagnostičke konfiguracije `tourist_aware_4000/6000` koristile su upravo isti
seed za trening i evaluaciju. Po novom pravilu to je greška.

### 2.6 Ada Ciganlija (SB-FINAL-010)

Tačka u katalogu (44,78917, 20,40222) je **pristupna tačka na ostrvu**, 38,6 m
od pešačke mreže. Ona je namerno izabrana umesto Nominatimovog centroida
ostrva, koji je 1,75 km dalje i nije mesto gde turista ulazi.

Ada nije deo referentnog centralnog HPC scenarija (`configs/hpc/`). Ako se
koristi, u radu treba navesti da je to ova pristupna tačka.

## 3. Dodatni problemi pronađeni tokom popravki

1. **YAML mape u jednom redu su se tiho ignorisale.**
   - Čitač nije podržavao zapis `{a: 1, b: 2}` i čitao ga je kao tekst, pa su sve vrednosti padale na podrazumevane.
   - Pogođeni su `speed_mps` u testovima (turisti su išli 1,15 m/s umesto zadatih 1,5 m/s) i `arrival_rates_per_minute: {...}` u dijagnostičkim konfiguracijama.
   - Sada se čitaju, uključujući ugnježdene liste i mape.
2. **Isti seed, različit scenario na Windows-u i Linux-u.**
   - `std::normal_distribution` i srodne funkcije implementirane su različito u MSVC-u i GCC-u.
   - Uvedene su prenosive verzije nad `mt19937_64`, čiji je izlaz standardizovan.
   - Populacija (rute, brzine, vremena polaska) je sada ista na obe platforme. Same putanje i dalje mogu da se razlikuju u poslednjim decimalama zbog `exp`/`log` biblioteka, pa **sve eksperimente iz rada pokreći na istoj platformi** (klasteru).
3. **Da li će se scenario uopšte pokrenuti zavisilo je od sreće sa seed-om.**
   - Šablon rute je dobijao 20 nasumičnih parova čvorova iz celog grada, uz uslov udaljenosti od 200 m do 1,5 km za pešake. Mnogi tipovi su ostajali bez ijednog šablona.
   - Sada se parovi biraju do 2.000 puta (jeftino), a ruta se računa samo za par koji zadovoljava uslov.
4. **Ulazak pešaka je bio O(čekaju × aktivni) po koraku.**
   - Sada se koristi mreža od 1 m kada čeka više od 16 pešaka.
   - 15.000 pešaka koji kreću istovremeno: 13,1 s → 3,4 s simulacije.
5. **Mreža samo za pešake nije mogla da se pokrene.** Šabloni su se pravili i za tipove agenata kojih nema u scenariju.
6. **Validacioni skript je radio samo na Windows-u** (fiksni `.exe`). Sada radi i na Linuxu; folder sa programima se zadaje sa `SMART_BELGRADE_BIN`.

## 4. Novo za HPC fazu

- **`run_summary.json`** (pored ostalih izlaza): seed, niti, populacija, turisti (završeni, prosečno putovanje i čekanje, preostala distanca), kašnjenja (ukupno, semafori, usporenje od gužve), provenijencija gužve i vremena (učitavanje, rutiranje, simulacija, ukupno). Za paketne pokrete više nije potrebno parsirati stdout.
- **`crowdless matrix <config>`** računa matricu vremena i dužina između svih znamenitosti iz kataloga, po izabranoj preferenciji i sa troškovima gužve ako su zadati. Parovi se računaju paralelno (OpenMP) nad jednom deljenom mrežom. To je ulaz za optimizator redosleda: 9 znamenitosti, 72 rute, oko 0,05–0,17 s.
- **Nove kolone u `congestion_snapshots.csv`:** `walkway_width_m`, `pedestrian_density_per_m2`, `pedestrian_mean_speed_mps`, `pedestrian_speed_factor`.
- **Determinizam:** 1 i 2 niti daju bit-identične izlaze na centralnom scenariju sa oko 2.000 aktivnih pešaka.
- **Učitana mreža je samo za čitanje** i može je deliti više simulacija u istom procesu (`run_belgrade(network, config)`). Učitavanje traje oko 1 s.

### Referentni protokol (`configs/hpc/`)

1. `central_train.yaml` (seed 1001): pravi troškove gužve.
2. `central_eval_shortest.yaml` i `central_eval_aware.yaml` (seed 2001): ocena na „neviđenom danu”.

Scenario:
- 9.000 pozadinskih pešaka (oko 2.000 istovremeno), 600 automobila i 150 bicikala u krugu od 2 km oko centra;
- 60 turista na ruti Trg republike → Skadarlija → Tašmajdan → Muzej Nikole Tesle → Slavija → Hram Svetog Save (oko 4 km);
- 6.600 s simulacije za oko 30 s na 2 jezgra.

Rezultati za tri evaluaciona seed-a (svih 60 turista završava turu u svakom
pokretanju):

| seed | najkraća: putovanje / čekanje [s] | izbegava gužvu: putovanje / čekanje [s] | razlika |
|---:|---:|---:|---:|
| 2001 | 3.676,7 / 126,6 | 3.619,8 / 57,9 | −57 s / −69 s |
| 2002 | 3.667,8 / 130,7 | 3.611,5 / 67,2 | −56 s / −64 s |
| 2003 | 3.619,7 / 127,2 | 3.563,4 / 61,9 | −56 s / −65 s |

## 5. Važan nalaz za rad

Pri realnim gustinama u centru **gužva na trotoarima skoro ne usporava hod**.
- Ukupno usporenje od gužve je 200–400 agent-sekundi na 9.000 pešaka, a čekanje na semaforima oko 650.000 agent-sekundi.
- Ušteda rute koja izbegava gužvu (oko 1,5% vremena, oko 50% čekanja) dolazi uglavnom od izbegavanja semafora.

Gužva u stvarnosti najviše pogađa turistu kroz **redove na samim
znamenitostima** (ulaz u muzej, vidikovac). To simulator još ne modeluje:
poseta ima fiksno trajanje. Ako je cilj rada „rute na osnovu gužve”, sledeći
korak modelovanja je kapacitet i red na znamenitostima, koji zavise od doba
dana.

## 6. Ograničenja koja ostaju (ne blokiraju HPC fazu)

- Širine trotoara su pretpostavke po tipu ulice, ne merenja.
- Nema tvrdog kapaciteta (admission control). Iznad oko 3 os/m² rezultat opisuje preopterećenje, a ne realan red.
- ORCA nema zidove, pa se pešaci bočno šire van pretpostavljene širine. Ograničenje brzine je zato mezoskopsko (po segmentu).
- Semafori su na stvarnim lokacijama (1.910 iz OSM-a), ali su ciklusi sintetički i nisu live.
- Potražnja (broj i raspored ljudi) je sintetička.
- Trajanje posete iz kataloga (30–60 s) je simbolično. Za rad treba staviti realna trajanja (npr. 45–60 min za muzej).
- Pravila skretanja i geometrija raskrsnica za vozila su uprošćeni (bez promene).

## 7. Pokretanje

Windows (gradi, testira, pokreće validaciju):

```powershell
.\POKRENI_VALIDACIJU.bat                     # build + CTest + 227 provera
python tools\pedestrian_density_campaign.py  # kampanja gustine (~1 min)
bin\crowdless.exe belgrade configs\hpc\central_train.yaml --root . --headless --threads 8
bin\crowdless.exe belgrade configs\hpc\central_eval_aware.yaml --root . --headless --threads 8
bin\crowdless.exe matrix configs\hpc\central_eval_shortest.yaml --root . --threads 8
```

Linux / HPC klaster:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
(cd build && ctest --output-on-failure)
SMART_BELGRADE_BIN=build python3 tests/run_comprehensive_validation.py
SMART_BELGRADE_BIN=build python3 tools/pedestrian_density_campaign.py
build/crowdless belgrade configs/hpc/central_train.yaml --root . --headless --threads $OMP_NUM_THREADS
```

## 8. Testovi

ID-jevi svih starih provera su sačuvani. Jedina namerno promenjena je
**A-016**, koja sada očekuje da pešak može da ide suprotno od jednosmerne
ulice (ivice 7, 6). Nove provere su dodate na kraj svoje kategorije:

| ID | provera |
|---|---|
| A-031 | zatvaranje jednosmerne ulice zatvara i pešački kontratok |
| B-032…B-036 | `.meta` provenijencija; isti seed odbijen; drugi seed prihvaćen; `oracle` dozvoljen; `run_summary.json` beleži politiku |
| C-031…C-033 | preostala distanca: 0 za završenu, pozitivna za prekid, manja od ukupne za delimičnu turu |
| D-026…D-028 | gustina usporava pešake; model neutralan na praznoj stazi; efekat veći od samog ORCA |
| E-021 | čekanje na semaforu pozitivno, ne veće od ukupnog, CSV jednak `run_summary.json` |
| G-022 | nove kolone gustine su konačne i u dozvoljenom opsegu |

Unit testovi (`tests/tests.cpp`) dobili su provere za:
- Weidmannovu krivu (0,790 pri 1 os/m², 0,452 pri 2 os/m²) i širine staza;
- kontratok i opciju `pedestrians_ignore_oneway: false`;
- YAML mape u jednom redu.

## 9. Izmenjeni i novi fajlovi

- `src/belgrade/belgrade_sim.hpp`, `src/belgrade/belgrade_sim.cpp`: model gustine, kontratok, komponente povezanosti, čekanje na semaforu, preostala distanca, provenijencija, prenosivi slučajni brojevi, uzorkovanje parova, ulazak pešaka
- `src/sim/main.cpp`: novi YAML ključevi, politika gužve, `run_summary.json`, komanda `matrix`
- `src/sim/yaml.cpp`, `src/sim/yaml.hpp`: mape u jednom redu
- `tests/tests.cpp`, `tests/run_comprehensive_validation.py`: nove provere, Linux podrška
- `tests/data/corridor_network/`: test koridor od 600 m
- `tools/pedestrian_density_campaign.py`: kampanja gustine
- `configs/hpc/*.yaml`: referentni protokol
- `data/belgrade/attractions_tourist.csv`: dodata Slavija
- `docs/HPC_SPREMNOST.md` (ovaj fajl), `docs/CONFIGURATION.md`, `README.md`
