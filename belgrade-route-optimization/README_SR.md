# FineTech | Simulacija saobraćaja i optimizacija turističkih ruta u Beogradu

Koliko vremena treba za obilazak znamenitosti ako se gužva menja, a brzina hoda unapred nije poznata? FineTech povezuje gradski simulator **CrowdLess Belgrade**, Monte Karlo procenu i izbor redosleda obilaska. Ispitujemo kako ubrzati simulacije, povećati preciznost za dati broj poziva i izabrati rutu koja dobro prolazi na novim scenarijima.

## [Otvori interaktivni demo](https://tadicmilica400-jpg.github.io/finetech/#overview)

Uporedi trajanja ruta, menjaj broj niti i istraži kako izbor Monte Karlo metode utiče na preciznost. Demo se otvara u pregledaču bez instalacije i prijave. Taster **P** pokreće prezentaciju.

[![FineTech — pregled rezultata i poređenje tri turističke rute](results/figures/dashboard.png)](https://tadicmilica400-jpg.github.io/finetech/)

**[Završni akademski izveštaj](docs/izvestaj.md)** · [Offline demonstracija](docs/DEMO.md) · [Provera pred predaju](docs/TASK7_IZVESTAJ.md) · [Usklađenost](docs/USKLADJENOST.md)

## Glavni nalazi

Extended je završio 134 koraka sa 69.668 poziva simulatora i bez nezavršenih tura. Za glavno poređenje koristimo 20 replikacija. One već sadrže prvih deset iz standardne kampanje. Ponovljene matrice takođe računamo jednom. Smoke i minimal su preliminarne provere.

| Pitanje | Nalaz | Uslovi |
|---|---|---|
| Kako se menja vreme sa brojem niti? | Ceo ogled do **6,42×** (154,07 → 23,99 s), MC blok do **7,10×** | N = 280, 20 odnosno 22 niti prema jednoj, isti optimizovani kod, medijane tri merenja |
| Koliki je zajednički doprinos optimizacije i niti? | **9,91×** za računski deo bez učitavanja mreže i izvoza izveštaja | Običan MC, polazna jedna prema optimizovane 22 niti, odnos proseka pet ponavljanja, prosečno 64,8 poziva |
| Kako dizajn uzorka utiče na preciznost? | Parovi smanjuju varijansu procene sredine **79,37%**, a povećavaju za CVaR95 **6,94%**. Stratifikacija povećava varijansu za sredinu **0,58%**, a smanjuje za CVaR95 **18,05%**. | Prema običnom MC pri N = 280. Za kašnjenje parovi smanjuju varijansu 18,27%, a stratifikacija je povećava 33,29%. |
| Koliko poziva zahteva adaptacija? | Parovi sa pilotom 40 daju **145,6 poziva** sa pilotom i **46,96%** manje vremena | Cilj ±20 s dostignut 5/5 puta prema fiksnih 280 poziva. Sa pilotom 20 uspeh je 3/5. |
| Da li se prednost održava u simulatoru? | **38,02%** kraće na izdvojenim matricama, **38,35%** u posebnom direktnom ogledu | Pet međustanica, 280 validacionih matrica. U 20 novih uparenih scenarija po redosledu završeno 360/360 obilazaka. |

2-opt je izabrao isti redosled kao potpuna pretraga uz 37 prema 120 evaluacija (69,17% manje). Na ispitanim težinama rizika izbor se nije menjao. U punom simulatoru početna tura traje 165,06 min, najbliži sused 152,12 min, a izabrana 101,75 min. Razlika je 63,31 min bez vremena poseta. Direktno su proverena tri redosleda.

[Extended tabele i slike](results/figures/extended/) · [Standard](docs/TASK4_IZVESTAJ.md) · [Puna simulacija](results/figures/task5/summary.csv) · [Tehnički prilozi](docs/ISTRAZIVANJE.md)

## Dashboard za prezentaciju

**Verzija sa rezultatima** dostupna je [na sajtu](https://tadicmilica400-jpg.github.io/finetech/) i u repozitorijumu. Posle preuzimanja i raspakivanja projekta otvoriti [dashboard/rezultati/index.html](dashboard/rezultati/index.html) u pregledaču. Ova verzija koristi agregate obe kampanje, a redoslede obilaska prikazuje dijagramom bez geografskih podataka.

**Puna lokalna verzija sa mapom i snimcima.** U raspakovanom lokalnom paketu otvoriti `index.html` u Chrome-u ili Edge-u. Na pripremljenom računaru radi i [12_DASHBOARD.bat](12_DASHBOARD.bat). Taster P uključuje prezentaciju. Strelicama se prolazi kroz osam koraka. Extended je početni prikaz. Preklopnik Standard prikazuje prethodna merenja.

Git sadrži izvorni kod i zbirne metrike. Mapa, snimci, generisani HTML pune verzije i privatni izlazi ostaju lokalno. Uz pripremljene snimke i obe sesije komanda `python tools/build_dashboard.py` samo čita rezultate i pravi lokalni `dashboard/index.html`. [Izvori, komande i redosled izlaganja](docs/DEMO.md).

## Tok podataka

1. YAML i lokalna OpenStreetMap mreža određuju model. Generator izvlači devet koordinata za potražnju, stope dolazaka, brzine i trajanje posete. Simulator ima zaseban seed.
2. OpenMP raspoređuje nezavisne scenarije na niti. Mreža je zajednička za čitanje, a stanje simulacije i zapisi odvojeni su po scenariju. Rezultati se obrađuju po indeksu.
3. Iz zapisa turista računaju se vreme kretanja i čekanja, verovatnoća kašnjenja, VaR95 i CVaR95. Pored običnog MC koristimo antitetičke parove, stratifikaciju po potražnji i adaptivno određivanje budžeta odvojenim pilotom.
4. Iz procenjenih vremena deonica nastaje usmerena matrica u sekundama po scenariju. Za fiksne krajeve i zadate međustanice iscrpna pretraga, najbliži sused i 2-opt minimizuju sredinu uvećanu za λ puta SD ili CVaR95. Izbor se proverava na novim scenarijima.

## Instalacija i osnovna demonstracija

Iz korena projekta u Windows PowerShell-u. Potrebni su CMake, Ninja, GCC sa C++17 i OpenMP i odgovarajući alati u PATH-u. RVO2 je u repozitorijumu. Provereno sa GCC 15.2 i OpenMP 4.5. Skripta za demonstraciju prepoznaje i MinGW i Ninja iz lokalne CLion instalacije. Opcioni grafički prikaz je isključen u ovom postupku.

**Podaci se pribavljaju zasebno.** Raspakovati timski snimak u `data/`. Za ture su potrebni `data/belgrade/nodes.csv`, `roads.csv` i `attractions_tourist.csv` u istom direktorijumu. Za sve testove potreban je i `data/palata_nauke/`. [Priprema podataka i alternativni OSM izvod](docs/PODACI.md) objašnjava kako dobiti mrežu. Novi izvod može dati drugačije rezultate, a katalog se pribavlja zasebno.

```powershell
cmake -S . -B build-final-clean -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
cmake --build build-final-clean --parallel 6
ctest --test-dir build-final-clean --output-on-failure
.\build-final-clean\crowdless.exe belgrade configs\belgrade_smoke.yaml --root . --threads 4 --headless
```

Ako direktorijumi mapa nedostaju, CMake isključuje odgovarajuće testove. Posle dodavanja podataka ponoviti konfiguraciju. Za demonstraciju pokrenuti [0_INTEGRACIJA.bat](0_INTEGRACIJA.bat) ili sledeću komandu.

```powershell
.\POKRENI_INTEGRACIJU.ps1
```

Skripta koristi zaseban `build-integration`, pokreće testove, poredi osam istih scenarija sa jednom i četiri niti, proverava saglasnost samostalnog optimizatora i proverava dve rute na četiri nova scenarija. U novom `results/outputs/integracija_*/` pogledati `benchmark.csv`, `risk.csv`, `optimization.csv` i `evaluation_risk.csv`. Opcija `-TestsOnly` preskače demonstraciju.

## Reprodukcija eksperimenata

Za Python deo testiran je Python 3.14. Instalirati pakete u istom interpreteru koji koristi PowerShell pokretač. Prva provera plana ne pokreće simulacije.

```powershell
python -m pip install -r requirements.txt
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode extended -Plan
```

- Za kratku proveru kampanje koristiti `.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode smoke`. Za nezavisnu reprodukciju glavne kampanje ukloniti `-Plan` iz gornje komande. To pokreće dug ogled. Prethodna faza koristi `-Mode standard`. Za prezentaciju se koriste postojeći rezultati. [Plan i režimi](docs/TASK4_PLAN.md) · [Nastavak prekinute kampanje](docs/INTEGRACIJA.md#task-4--pokretanje-i-nastavak).
- Za direktnu proveru tri redosleda nakon gornjeg builda koristiti `python tools/validate_routes.py --build build-final-clean`. Potrebna je lokalna mapa. Skripta učitava već izabrane rute iz objavljene tabele i pravi nov folder `results/outputs/task5_*/`.
- Za pregled bez simulacije dostupni su [postojeći grafikoni](results/figures/extended/plots/). Vremena zavise od procesora, napajanja, biblioteka i opterećenja.

Za dodatnu zbirku od 227 provera podesiti `$env:SMART_BELGRADE_BIN=(Resolve-Path build-final-clean).Path`, pa pokrenuti `python tests/run_comprehensive_validation.py`. Skripta obnavlja radne direktorijume pod `results/test_results/`. Sačuvati prethodne lokalne provere pre ponavljanja.

## Organizacija i doprinosi

| Lokacija | Sadržaj |
|---|---|
| [src/belgrade](src/belgrade/), [src/sim](src/sim/), [src/intersection](src/intersection/) | Mreža, kretanje, kašnjenja i model raskrsnice |
| [src/hpc](src/hpc/) | Generator, paralelno izvršavanje, statistika, matrice i pretrage. Podfolder reference čuva raniji model |
| [configs/hpc](configs/hpc/), [tools](tools/), [tests](tests/) | Konfiguracije, automatizacija i testovi |
| [docs](docs/), [results](results/) | Metodologija, [evidencija ogleda](results/eksperimenti.md), obrađene tabele i grafikoni |

- **Nina Kaljević** — simulacioni model u istraživačkom toku, generator scenarija, osnovni Monte Karlo i početna OpenMP paralelizacija.
- **Milica Tadić** — napredno uzorkovanje, procena rizika, optimizacije memorije i prenosa matrica, profilisanje, integracija i eksperimentalna evaluacija.
- **Sofija Spahić** — model izbora redosleda, potpuna pretraga, najbliži sused, 2-opt i evaluacija pretraga.
- **Zajednički rad** — osnova simulatora, scenario Beograda, oblik ulaza i izlaza i povezivanje rezultata tri istraživačka dela.

## Ograničenja i izvori

Potražnja i brzine su sintetičke. Model nije kalibrisan za prognozu stvarnog dolaska. Matrice aproksimiraju deonice. Simulirane ture imaju promenljiva čekanja i izabrane pešačke putanje. Rezultat 2-opt važi za ispitanu instancu. Adaptivno uzorkovanje ponekad promašuje cilj preciznosti, a mali uzorak ne daje pouzdanu procenu ekstremnih kašnjenja.

[Arhitektura simulatora](docs/ARHITEKTURA_BEOGRAD.md) · [Validacija kretanja](docs/HPC_SPREMNOST.md) · [OpenStreetMap, © autori, ODbL](https://www.openstreetmap.org/copyright) · [Licence i izvori](THIRD_PARTY_NOTICES.md)
