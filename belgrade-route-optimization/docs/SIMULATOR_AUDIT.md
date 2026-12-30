# Smart Belgrade — završni audit simulatora

Datum: 2026-12-06
Status: **READY za narednu HPC razvojnu fazu, uz ograničenja iz ovog izveštaja**

## Sažetak dokaza

- Čist Windows/MSVC build: PASS, bez compiler warninga u prikazanom logu.
- CTest: 9/9 grupa PASS.
- Postojeći C++ suite: 85/85 provera PASS.
- Novi release suite: **213/213 PASS**, 0 FAIL, 0 SKIP, 0 ERROR.
- Potvrđeni defekti: 1.
- Ispravljeni defekti: 1.
- Preostali critical/high defekti: 0.

Mašinski rezultati su u `results/test_results/test_manifest.csv` i
`results/test_results/test_results.csv`. Kompletan tekst izvršavanja je u
`results/test_results/full_validation.log`, a pojedinačni procesni logovi u
`results/test_results/logs/`.

## Okruženje

- Windows x64, Visual Studio 2026 Developer PowerShell 18.10.3.
- MSVC 19.51.36260, CMake/Ninja, Release konfiguracija.
- Python 3.14 za stdlib test runner i proveru vizualizacije.
- OpenMP proveravan sa 1, 2 i 4 niti.
- Autoritativni paket nije imao `CLAUDE.md` ni `AGENTS.md`.

## Pokrivenost

| Kategorija | Izvršeno | PASS |
|---|---:|---:|
| A* i graf | 30 | 30 |
| Congestion-aware rutiranje | 31 | 31 |
| Turistički itinerari | 30 | 30 |
| Agenti i population accounting | 25 | 25 |
| Semafori, raskrsnice i bezbednost | 20 | 20 |
| YAML i konfiguracioni panel | 20 | 20 |
| CSV i congestion metrike | 21 | 21 |
| Numerička stabilnost i reproduktivnost | 15 | 15 |
| Integracija i end-to-end | 21 | 21 |
| **Ukupno** | **213** | **213** |

Testovi koriste produkcioni C++ kod. `route_probe` izlaže samo deterministički
upit nad pravim `BelgradeNetwork`; očekivani A* rezultat na malom grafu dodatno
računa nezavisni Python Dijkstra oracle.

## Šta je provereno

- Usmerenost, modalna pristupačnost, zatvaranja, nedostupni ciljevi, optimalnost
  na kontrolisanom grafu i determinističko rutiranje.
- Congestion troškovi, prior uzorka, granice vremenskog prozora, modalno
  razdvajanje, nedostajući/neispravni CSV i negativni/nefinite podaci.
- Kompletan turistički životni ciklus, završna etapa, delimičan itinerar,
  trajanje poseta, identitet i completion metrike.
- Initial/dynamic populacije, conservation invariants, spawn/remove brojači,
  konačni položaji, brzine i vremenske oznake.
- Pet determinističkih tipova raskrsničkih scenarija sa 1/2/4 niti, faze
  semafora i nezavisni pregled sačuvanih koordinata.
- YAML granice, uključujući `dt=20`, negativnu populaciju, nedostajući input,
  nepoznat mod i routing preference.
- Sheme i unutrašnja konzistentnost svih pet izlaznih CSV tipova.
- `dt=0.1`, `0.25`, `0.5`, nevalidne vrednosti, fiksni/promijenjeni seed,
  1/4 niti i headless/trajectory konzistentnost.
- Sintetički, full-graph smoke, realni centralni, turistički,
  congestion-aware i intersection end-to-end scenariji.

## Congestion-aware istraga

Model je **offline i statičan po jednom pokretanju**: prethodni snapshot se
agregira u fiksnu cenu veze pre računanja rute. Zato klasičan problem FIFO
time-dependent rutiranja nije primenljiv u trenutnoj implementaciji; ne postoji
promena cene dok je agent već na putu. Testovi eksplicitno proveravaju prozore
pre prvog, na granici i posle poslednjeg snapshot-a.

U realnom centralnom scenariju (isti seed, 2400 s, 20 turista):

| Režim | Završeni | Prosečno čekanje | Prosečno vreme |
|---|---:|---:|---:|
| shortest-distance | 20/20 | 85,16 s | 1754,86 s |
| congestion-aware | 20/20 | 44,00 s | 1737,59 s |

Ovo potvrđuje ispravnost konkretnog izbora za dati snapshot, ali nije tvrdnja
da congestion-aware mora pobediti za svaki seed ili konačan vremenski horizont.
Raniji rezultat 14/20 naspram 9/20 može biti očekivan ako skuplja ruta produži
put izvan 4000 s; broj završenih nije sam po sebi oracle optimalnosti.

## Pronađeni i ispravljeni problem

`SB-001`: headless run je ostavljao stari `trajectories.csv`. Sada se tačno
konfigurisani stari trajectory fajl uklanja pre headless izvršavanja. Test
`G-020` pravi stale fajl, pokreće simulator i potvrđuje da je uklonjen.

## Performanse i stabilnost

- Full-city smoke: učitavanje 2,63 s, rute 0,22 s, simulacija 0,005 s.
- Centralni shortest: učitavanje 2,60 s, rute 0,42 s, simulacija 6,25 s.
- Centralni congestion-aware: učitavanje 3,80 s, rute 0,57 s, simulacija 7,66 s.
- Vizualizacija centra: 55.541 segment, prvi kadar 0,97 s, peak procesa
  205,6 MB u ovom izvršavanju.
- Release suite: oko 40 s zbirnog vremena pojedinačnih testova.

Ovo su izmerene vrednosti na jednom računaru, ne HPC benchmark.

## Release gate

Svih 14 zahteva release gate-a koji se mogu automatizovati je zadovoljeno.
Interaktivni klikovi u Tk GUI-u nisu automatizovani; parser, preseti,
serijalizacija i runtime primena konfiguracije jesu. Nema poznatog critical ili
high defekta u rutiranju, turističkom izvršavanju ili integritetu podataka.

Simulator je zato **READY za budući HPC razvoj**, ali nije proglašen
kalibrisanim digitalnim blizancem realnog saobraćaja Beograda.
