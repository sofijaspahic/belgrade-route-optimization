# Zajednički ogled FineTech

## Poređenje metoda uzorkovanja

Za običan, antitetički i stratifikovani Monte Karlo koristi `8_STRATIFIKACIJA.bat` ili `./POKRENI_STRATIFIKACIJU.ps1 -Mode smoke -Threads 4`. Program `compare_mc` generiše ponderisane scenarije i poziva isti simulator i optimizator kao integrisani ogled. Za svaki broj scenarija računa rizik **fiksne** ture iz individualnih zapisa. Na najvećem uzorku dodatno ocenjuje redoslede iz matrica sa odgovarajućim težinama. Rezultati pretrage na tim matricama su trening procene. Za nezavisnu proveru koristi nove seedove.

[Dizajn i reprodukcija](ISTRAZIVANJE.md) · [Rezultati i ograničenja provera](TASK1_IZVESTAJ.md)

## Pokretanje

Windows zahteva CMake 3.16 ili noviji, Ninja i GCC sa OpenMP podrškom. Skripta traži MinGW i Ninja iz CLion instalacije ili koristi PATH. Za punu probu potrebna je lokalna mreža sa katalogom `data/belgrade/attractions_tourist.csv`. Vidi [pripremu podataka](PODACI.md).

- Pokreni `0_INTEGRACIJA.bat`. Svako pokretanje pravi novi folder `results/outputs/integracija_<datum_vreme>` sa kopijom konfiguracije. Originalni rezultati ostaju u svojim folderima.
- Za proveru bez gradskih mapa pokreni `./POKRENI_INTEGRACIJU.ps1 -TestsOnly`. CTest označava testove odsutnih mapa kao isključene. Delimično pripremljeni direktorijumi i dalje podležu proveri.
- Za ručnu proveru u drugom okruženju koristi komande ispod. Direktno pokretanje ponovo koristi izlazni folder iz YAML-a i zamenjuje prethodne matrice tog ogleda.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
build/run_monte_carlo configs/hpc/integracija.yaml --root .
build/optimize_route configs/hpc/integracija.yaml --root .
```

## Kako se bira ruta

1. Ninin generator daje devet koordinata po scenariju. Simulator procenjuje kašnjenja. Istih osam scenarija računa se sa jednom i četiri niti. Program prekida rad ako se matrice ili rezultati turista razlikuju.
2. Sofijini algoritmi sabiraju deonice unutar svake matrice. Parametar `monte_carlo.criterion` bira E[T] + λ · SD(T) za `sd` ili E[T] + λ · CVaR95(T) za `cvar95`. Stare konfiguracije bez tog polja koriste SD. Za λ = 0 oba kriterijuma minimizuju sredinu.
3. Milicin modul proverava ocenu izabranog redosleda. Skripta dodatno poredi redosled i vrednost cilja sa zasebnim programom koji ponovo učitava CSV matrice.
4. Početna i izabrana ruta prolaze kroz pun simulator na četiri nova scenarija. Trening koristi seedove 1001–1008 i ulazni seed 12345. Provera koristi 2001–2004 i 54321.

## Tumačenje rezultata

| Fajl | Šta se proverava |
|---|---|
| `benchmark.csv` i `benchmark_runs.csv` | Vreme simulacije sa matricama, broj niti i slaganje sa referencom |
| `train/route_totals.csv` i `risk.csv` | Vremena iz matrica i rizik odabrane rute na treningu |
| `optimization.csv` | Četiri algoritma i λ iz liste `lambdas`, samo trening |
| `evaluation.csv` | Oba redosleda po novom seedu, trajanja iz simulatora i matrica, završeni turisti |
| `evaluation_risk.csv` | Rizik na novim scenarijima za jednu unapred izabranu `monte_carlo.lambda`, ovde 1 |

T je vreme kretanja i čekanja u sekundama. Posete utiču na tok simulacije, ali se njihovo trajanje oduzima iz T. Matrice koriste procenu puta sa zabeleženim kašnjenjima. Simulator prati pojedinačne turiste prema konfigurisanom pravilu izbora puta. Ove dve procene se mogu razlikovati.

Na proveri je jedno posmatranje prosek vremena šest turista u jednom scenariju. Kolona `p_late` meri koliko često taj prosek prelazi 3000 s. U zasebnom eksperimentu `paired_mc` meri se udeo pojedinačnih turista koji kasne. Te dve verovatnoće se razlikuju. Ako ijedan turistički obilazak ostane nezavršen, zbirne procene rizika na proveri ostaju prazne za obe rute. Brojači i pojedinačni ishodi ostaju sačuvani.

VaR95 je prvi ishod na kojem kumulativna masa dostiže 95%. CVaR95 obuhvata tačno gornjih 5% mase, uključujući potreban deo graničnog ishoda. Opisni p95 u konzoli koristi linearnu interpolaciju. Za manje od 20 jednako ponderisanih ishoda i VaR95 i CVaR95 jednaki su maksimumu. Mali ogled služi proveri toka programa. Za zaključke o riziku i skaliranju potrebni su veći uzorci i nezavisna ponavljanja.

## Raniji eksperimenti

Programi `main_hpc` i `study` ostaju u `src/hpc/reference` radi reprodukcije starog postupka. Za integrisane rezultate koristi `run_monte_carlo`. Za obične i antitetičke parove sa devet koordinata koristi `build/paired_mc configs/hpc/parovi_9d.yaml results/outputs/novi_parovi` sa prethodno nepostojećim izlaznim folderom. Prikaz ture koristi `configs/hpc/milica_replay.yaml` i `tools/build_replay.py`.

## Adaptivno uzorkovanje za istu turu

Za kratku proveru pokreni `9_ADAPTIVNO_UZORKOVANJE.bat`. Komanda `./POKRENI_ADAPTIVNO_UZORKOVANJE.ps1 -Mode small -Threads 4` poredi fiksni i adaptivni N za sve tri metode. Opcija `-Matched` dodaje nezavisan fiksni uzorak sa istim brojem poziva kao pilot i glavni uzorak zajedno.

Program `adaptive_mc` koristi postojeće matrice po scenariju i čuva turiste u odvojenim folderima faza. Redosled ture je fiksiran. U novom folderu `results/outputs/adaptive_*` prvo pogledaj `comparison.csv`, zatim `replications.csv` za pojedinačne statuse i `units.csv` za proveru izbora N. [Metodologija](ISTRAZIVANJE.md) i [testovi i rezultati](TASK2_IZVESTAJ.md) objašnjavaju šta znači pogodak ciljne poluširine.

## HPC profilisanje i skaliranje

`10_HPC_PROFILISANJE.bat` pokreće samo kratku proveru. Iz korena repozitorijuma u PowerShell-u radi i `./POKRENI_HPC_PROFILISANJE.ps1 -Mode smoke`. Potrebni su lokalna mreža Beograda, CMake, Ninja, C++17 sa OpenMP-om i Python 3. Za grafikone je potreban Matplotlib iz `requirements.txt`. [Izveštaj](TASK3_IZVESTAJ.md) sadrži komande za svaki režim.

Program `profile_hpc` meri jedan pokušaj. Python skripta postavlja uslove, menja redosled, proverava rezultate i izračunava zbirne pokazatelje. `summary.csv` koristi medijane, a `benchmark.csv` prikazuje svako merenje. `warmup.csv` postoji samo kada je zagrevanje uključeno. `environment.json` čuva podatke mašine, stanja koda i builda. Prilikom direktnog poziva izvršne datoteke koristi se odeljak `benchmark` iz pojedinačnog YAML-a. Lista niti i ponavljanja u `series` služi pokretaču.

Zajednički odeljak na najvišem nivou YAML-a za `profile_hpc`, `compare_mc`, `adaptive_mc` i `run_monte_carlo` može izgledati ovako.

```yaml
execution:
  profile: false
  schedule: dynamic
  chunk: 1
  optimized: true
  io: export
```

Bez ovog odeljka integrisani programi koriste optimizovane brojače, dynamic sa blokom 1 i prethodni CSV režim legacy. Za static se koristi podrazumevana raspodela uz `chunk: 0`. Za guided i dynamic veličina bloka mora biti pozitivna. Režim export koristi matricu u memoriji i čuva CSV. Režim memory ne izvozi matrice i ne treba ga koristiti ako naredni program čita fajlove iz `matrices/`. Za takav ogled koristiti nov folder. Za reprodukciju starog načina rada zadati `optimized: false`, `io: legacy` i `schedule: dynamic` uz `chunk: 1`.

## Task 4 | Pokretanje i nastavak

[Standardna kampanja](TASK4_IZVESTAJ.md) obuhvata 108 završenih koraka. Objavljeni su [rezultati](../results/figures/task4/) za jednu mašinu i jednu sesiju. Za ponovno crtanje iz tabela bez simulacija koristi `python tools/plot_final.py results/figures/task4 task4-grafikoni`.

[Plan](TASK4_PLAN.md) i [izveštaj kratke provere](TASK4_SMOKE.md) opisuju budžete i granice poređenja. `11_FINALNI_EKSPERIMENTI.bat` pokreće smoke. PowerShell ulaz podržava režime smoke, minimal, standard i extended. Opcija `-Plan` samo ispisuje raspored. Stvarna kampanja najpre gradi Release i pokreće CTest.

```powershell
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode standard -Plan
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode smoke -Experiment J -Plan
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode smoke -OutputDir results/outputs/moj_smoke
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode smoke -Resume results/outputs/moj_smoke
```

Za pojedinačni eksperiment koristiti `-Experiment` sa slovom A–K. Pokreću se i potrebni prethodni koraci. Za nastavak koristiti isti režim i koren kampanje. Identitet kampanje obuhvata mašinu, izvršne datoteke i konfiguraciju. Potpuni koraci sa podudarnim ulazom ponovo se koriste. Prekinuti korak dobija novi direktorijum pokušaja i izvršava se od početka. Stare sesije ostaju dostupne.

`tools/final_campaign.py` generiše YAML iz šablona i profila. `comparison.plain_only` izdvaja običnu kontrolu za K. `benchmark.optimize: false` omogućava izvoz matrica bez izbora nove rute. Podrazumevani režimi postojećih programa ostaju dostupni. `tools/final_checks.py`, `tools/analyze_final.py` i `tools/plot_final.py` proveravaju uzorke, agregiraju i crtaju rezultate unutar nove sesije. Sirovi izlazi ostaju lokalno pod `results/outputs/`.

## Task 5 | Provera bez novog izbora rute

Iz korena nakon [Release builda](../README.md) pokrenuti `python tools/validate_routes.py --build build-task5-clean`. Ulaz su [konfiguracija](../configs/hpc/task5_routes.yaml) i redovi train iz [Taska 4](../results/figures/task4/route_scores.csv) za pet međustanica, CVaR95 i λ = 1. Program menja samo međustanice u kopijama YAML-a. Provera koristi osam niti, iste nove scenarije i isti horizont i rok. Polazište i odredište su fiksni.

U lokalnom direktorijumu `results/outputs/task5_*/` nalaze se tri YAML-a i tri direktorijuma izvršavanja. `summary.csv` sadrži agregate u sekundama, a `paired.csv` povezuje procenu iz matrice i punu simulaciju pomoću internog seeda. Prazna vremena označavaju nepotpunu grupu. [Tumačenje i ograničenja](TASK5_IZVESTAJ.md).
