# Monte Karlo ogledi

Generator scenarija, OpenMP izvršavanje, izbor redosleda i procena rizika rade u jednom programu, `main_hpc`. Mapa je cela OSM mreža Beograda, a potražnja je sintetička.

## Pokretanje

Ovaj dokument opisuje starije oglede. Za zajednički program vidi [Integraciju](INTEGRACIJA.md).

| Konfiguracija | Namena | Scenariji | Niti | Ponavljanja |
|---|---|---:|---|---:|
| `configs/hpc/provera.yaml` | kratka provera | 56 + 4 | 1–28 | 1 |
| `configs/hpc/monte_carlo_local.yaml` | merenje ubrzanja | 280 + 30 | 1–28 | 5 |
| `configs/hpc/ogled_ture.yaml` | izbor redosleda i provera | 280 + 30 | 28 | 1 |

Prvi broj scenarija služi za izbor redosleda, a drugi za proveru na novim seedovima.

`./POKRENI_MONTE_CARLO.ps1` gradi program iz koda (GCC i Ninja iz CLion-a), pokreće testove i zatim konfiguraciju zadatu sa `-Name`. Na Linuxu:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
(cd build && ctest --output-on-failure)
build/main_hpc configs/hpc/provera.yaml
```

Izlazni folder iz YAML-a ne sme već da postoji. Grafici:

```bash
python tools/plot_reference_mc.py ubrzanje results/outputs/<folder> results/figures/ubrzanje.png
python tools/plot_reference_mc.py tura results/outputs/<folder> results/figures/ogled_ture.png
```

## Scenario

`generate_scenario` prima sedam brojeva iz [0, 1] i zaseban seed simulatora. Prvi bira nisku, srednju ili visoku potražnju (verovatnoće 0,5, 0,3 i 0,2, faktori 0,65, 1 i 1,6). Sledeća tri menjaju stope dolaska vozila, bicikala i pešaka za ±10%, a poslednja tri njihove prosečne brzine za ±10%. Te granice su pretpostavke. Svi ulazi i seedovi se određuju pre paralelnog dela.

## Paralelizacija

- Mreža se učita jednom i niti je samo čitaju. Svaki scenario ima svoje stanje.
- OpenMP deli scenarije sa `schedule(dynamic, 1)`. Unutar scenarija nema novih paralelnih regiona.
- Kašnjenja po deonicama sabiraju se u memoriji. CSV sa snimcima upisuje se samo uz `save_snapshots: true`.
- Kada program radi bez grupe scenarija (`crowdless`), petlje po pešacima i vozilima i dalje koriste više niti.

## Kako se meri ubrzanje

- Meri se simulacija i izrada matrica. Učitavanje mape, izbor redosleda i provera nisu uključeni.
- Pre merenja ide jedno zagrevanje koje se ne računa.
- Svako drugo ponavljanje ide od najvećeg broja niti ka najmanjem, da zagrevanje procesora ne pogodi uvek isti red.
- Ubrzanje je odnos medijana, T(1)/T(p). Efikasnost je ubrzanje podeljeno brojem niti.
- `schedule_limit` je najveće ubrzanje koje dozvoljava podela ovih scenarija na p jednakih jezgara.
- Posle svakog pokretanja matrice se porede sa rezultatom na jednoj niti. Ako se razlikuju, program prijavljuje grešku.

Broj 280 je deljiv sa svakim brojem niti iz merenja. Sa 28 scenarija i 20 niti neke niti dobijaju dva scenarija, a neke jedan, pa je ubrzanje i u idealnom slučaju samo oko 14.

## Izbor redosleda i prognoza

Svaki scenario daje jednu usmerenu matricu vremena. Optimizator bira redosled po E + λ·SD, a modul za rizik za izabrani redosled računa VaR, CVaR, verovatnoću prekoračenja roka i E + λ·CVaR. Vrednosti te dve funkcije cilja ne treba porediti.

Za prognozu se kašnjenja iz svih trening scenarija spajaju, ponderisano brojem prolazaka. Ranija verzija je koristila samo prvi scenario. Vreme turiste sa brzinom V je D/V + d, gde je D dužina rute, a d procenjeno kašnjenje. Verovatnoća kašnjenja koristi normalnu raspodelu brzine sa granicama iz konfiguracije.

Oba redosleda se zatim puštaju u simulator na istim novim scenarijima, sa istim istorijskim kašnjenjima. Zato se u `comparison.csv` računa razlika po parovima i njen približni 95% interval.

## Izlazi

| Fajl | Sadržaj |
|---|---|
| `benchmark.csv`, `benchmark_runs.csv` | zbirno i svako pojedinačno merenje |
| `train/scenarios.csv`, `train/matrices/` | ulazi i matrica svakog scenarija |
| `historical_matrix.csv` | matrica za prognozu, iz svih trening scenarija |
| `routes.csv` | rezultat četiri metode |
| `convergence.csv`, `risk.csv` | konvergencija proseka i rizik izabrane rute |
| `baseline_evaluation.csv`, `selected_evaluation.csv` | prognoza i ostvareno vreme po scenariju |
| `baseline_tourists.csv`, `selected_tourists.csv` | svaki turista posebno |
| `comparison_scenarios.csv`, `comparison.csv` | poređenje početnog i izabranog redosleda |

## Ograničenja

- Potražnja, semaforski ciklusi i širine staza su sintetički, pa rezultat važi za ovaj model.
- Matrica se računa sa prosečnom brzinom turiste i sa putem koji zaobilazi zabeležena kašnjenja. Zato se između scenarija malo menja (SD oko 7 s), a ostvarena vremena više (SD oko 172 s). CVaR iz matrica opisuje samo tu manju promenljivost.
- Izabrani redosled je isti za svako ispitano λ (0, 0,5, 1, 2 i 10). Glavni deo uštede je kraći put.
- Poseta traje 60 s po mestu, što je simbolična vrednost.
