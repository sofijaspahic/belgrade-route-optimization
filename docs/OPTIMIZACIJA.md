# Optimizacija redosleda obilaska

Dati su pocetak, kraj i skup znamenitosti koje turista mora da obidje. Trazi se
redosled sa najmanjim ocekivanim vremenom putovanja i malim rizikom od kasnjenja.

## Model

- **Graf.** Cvorovi su znamenitosti. Tezina usmerene grane (a, b) je vreme
  putovanja od a do b i moze da se razlikuje od tezine (b, a).
- **Ogranicenja.** Pocetak i kraj su fiksni, a svaka medjulokacija se posecuje
  tacno jednom. Pocetak i kraj smeju da budu isto mesto.
- **Scenariji.** Svaki Monte Karlo scenario s daje svoju matricu vremena.

### Funkcija cilja

Sledeći opis se odnosi na podrazumevani kriterijum `sd`. Uz `monte_carlo.criterion: cvar95` sve pretrage koriste E[T] + λ · CVaR95(T). Isti kriterijum koristi i završna ocena u [zajedničkom programu](INTEGRACIJA.md).

J(R) = E[T_R] + λ · SD(T_R)

T_R je ukupno vreme rute R. Za svaki scenario se prvo saberu sve deonice, pa se
tek onda iz tih zbirova racunaju ocekivanje i standardna devijacija. Tako se
uzima u obzir da su kasnjenja na deonicama povezana: guzva obicno uspori vise
deonica istog dana. Sabiranje devijacija pojedinacnih deonica bi to zanemarilo.

SD se racuna deljenjem sa brojem scenarija N, isto kao varijansa u
`risk_metrics.cpp`. Vece λ vise kaznjava nepouzdane rute, a λ = 0 gleda samo
prosek.

Integrisani program eksplicitno prosleđuje isti kriterijum pretrazi i funkciji
`evaluate_route`. Samostalan C++ poziv `evaluate_route` bez poslednjeg argumenta
podrazumeva CVaR95. Konfiguracije za `optimize_route` i `run_monte_carlo` bez
`monte_carlo.criterion` koriste SD. Vrednosti J porediti pri istom kriterijumu i λ.

### Nedostupne deonice

Red matrice sa `found=0` i par koji ne postoji u fajlu dobijaju trosak
+beskonacno. Ruta koja je neizvodljiva u bar jednom scenariju je neizvodljiva u
celini. U izlazu ima `feasible=0` i prazna polja umesto vrednosti.

## Algoritmi

| Metoda | Kako radi | Broj procena rute |
|---|---|---|
| bazni redosled | redosled iz konfiguracije, bez izmene | 1 |
| egzaktna metoda | proverava svih n! redosleda; referenca za male n | n! |
| Nearest Neighbor | uvek dodaje medjulokaciju sa kojom dosadasnja putanja ima najmanje J | oko n²/2 |
| 2-opt | polazi od Nearest Neighbor rute i obrce delove dok se J smanjuje | oko n²/2 po prolazu |

- **2-opt i usmereni troskovi.** Kada se deo rute obrne, njegove unutrasnje
  deonice se prelaze u suprotnom smeru. Zato se posle svakog obrta ponovo racuna
  cela ruta, a ne samo dve izmenjene granice.
- **Nearest Neighbor u slepoj ulici.** Ako nijedna preostala medjulokacija nije
  dostupna, preostale se dodaju baznim redosledom i ruta je neizvodljiva. 2-opt
  od nje i dalje moze da dodje do izvodljive.
- 2-opt ne garantuje optimum. Garantuje samo da nije losiji od pocetne rute.

## Fajlovi

| Fajl | Sadrzaj |
|---|---|
| `src/hpc/tsp.hpp`, `tsp.cpp` | graf, ogranicenja i cetiri metode; rade sa bilo kojom funkcijom cene |
| `src/hpc/optimizer.hpp`, `optimizer.cpp` | ucitavanje matrica, J(R) i poredjenje metoda |
| `src/hpc/optimize_route.cpp` | program za komandnu liniju |
| `tests/test_optimizer.cpp` | testovi |
| `tools/optimization_campaign.py` | trening, optimizacija i provera u simulatoru |
| `tools/plot_optimization.py` | grafikoni |

### Ulaz

Jedan CSV po scenariju, u formatu komande `crowdless matrix`. Koriste se kolone
`from_name`, `to_name`, `found` i `estimated_s`. Svi fajlovi moraju imati iste
znamenitosti u istom redosledu, inace program prijavljuje gresku. Matrice iz
drugog generatora scenarija mogu da se koriste ako imaju ove kolone: treba ih
staviti u folder zadat kljucem `matrices`.

### Izlaz

`optimization.csv` ima jedan red po metodi i λ: `route` (redosled),
`objective_s` (J), `mean_s`, `sd_s`, `gap_percent` (odstupanje od egzaktnog
resenja), `evaluations` i `runtime_ms`.

Iz C++ koda:

```cpp
const auto scenarios = hpc::load_scenarios({"seed_1001.csv", "seed_1002.csv"});
const auto problem = hpc::make_problem(scenarios, "Republic Square",
                                       {"Skadarlija", "Slavija"}, "Saint Sava Temple");
const auto results = hpc::optimize_route(problem, scenarios.times, 0.5);
```

## Pokretanje

Bez mape:

```powershell
& .\build\Release\optimize_route.exe configs/hpc/optimization_synthetic.yaml --root .
python tools\plot_optimization.py results\outputs\optimization_synthetic
```

Sa mapom u `data/belgrade` (isto vazi i za `optimization_popularity`):

```powershell
$env:SMART_BELGRADE_BIN = "build\Release"
python tools\optimization_campaign.py configs\hpc\optimization_central.yaml --threads 4
python tools\plot_optimization.py results\outputs\optimization_central
```

Kampanja radi u tri koraka:

1. Za svaki trening seed pokrece simulaciju, a `matrix` od njene guzve pravi
   jednu matricu vremena.
2. Optimizator poredi metode za svako λ.
3. Bazna ruta i sve pronadjene rute simuliraju se na evaluacionim seedovima kojih
   nema u treningu. Beleze se vreme, cekanje, duzina i procenat zavrsenih obilazaka.

## Rezultati na vestackim primerima

`configs/hpc/optimization_synthetic.yaml`: po 20 nasumicnih primera za svaku
velicinu, 100 scenarija, λ = 1. Vrednost je prosecno odstupanje J od egzaktnog
resenja.

| medjulokacija | bazni redosled | Nearest Neighbor | 2-opt | 2-opt nasao optimum | egzaktna metoda, vreme | 2-opt, vreme |
|---:|---:|---:|---:|---:|---:|---:|
| 3 | 41,7 % | 9,2 % | 1,9 % | 18/20 | 0,005 ms | 0,009 ms |
| 4 | 55,6 % | 17,8 % | 1,3 % | 18/20 | 0,022 ms | 0,020 ms |
| 5 | 70,6 % | 23,3 % | 5,7 % | 9/20 | 0,128 ms | 0,034 ms |
| 6 | 82,7 % | 17,9 % | 3,4 % | 9/20 | 0,853 ms | 0,053 ms |
| 7 | 85,4 % | 21,4 % | 7,1 % | 11/20 | 6,792 ms | 0,080 ms |
| 8 | 101,4 % | 22,7 % | 6,0 % | 8/20 | 58,492 ms | 0,137 ms |

![Kvalitet i vreme izvrsavanja](../results/figures/optimization_synthetic_methods.png)

![Uticaj parametra lambda](../results/figures/optimization_synthetic_lambda.png)

Kod egzaktnih resenja, prelazak sa λ = 0 na λ = 2 smanjuje SD u proseku za 14,5 %,
a produzava ocekivano vreme za 1,9 %.

Ovi primeri proveravaju algoritme. Vremena i kasnjenja u njima su izmisljena i ne
opisuju Beograd.

## Rezultati na mapi centra Beograda

Deset trening seedova (1001–1010) i pet evaluacionih (2001–2005), pesacenje.
Prosek je preko evaluacionih seedova, po 60 turista u svakom.

**Centralna tura** (`optimization_central.yaml`, 4 medjulokacije). Bazni redosled
je vec optimalan: sve metode za svako λ daju istu rutu, J(λ = 0) = 3.156,6 s i
SD = 5,4 s. U simulatoru je putovanje trajalo 3.689 s, uz 63 s cekanja i 100 %
zavrsenih obilazaka.

**Duza tura** (`optimization_popularity.yaml`, 5 medjulokacija). Bazni redosled
prati popularnost znamenitosti, a ne njihov polozaj.

| ruta | J(λ = 0) iz matrica | SD iz matrica | vreme u simulatoru | cekanje | duzina | zavrseno |
|---|---:|---:|---:|---:|---:|---:|
| bazni redosled | 7.122,8 s | 10,2 s | 8.396 s | 114 s | 9,53 km | 99,7 % |
| Nearest Neighbor | 7.436,5 s | 25,5 s | 8.750 s | 124 s | 9,92 km | 98,0 % |
| 2-opt i egzaktna metoda | 4.940,0 s | 20,6 s | 5.797 s | 40 s | 6,62 km | 100 % |

- Optimalna ruta je u simulatoru bila oko 31 % brza od bazne.
- Nearest Neighbor je ovde losiji i od baznog redosleda: prvo bira blisku
  Skadarliju, pa na kraju mora da se vrati do Kalemegdana. 2-opt to ispravlja i
  nalazi isto resenje kao egzaktna metoda.
- Za λ = 0, 0,5, 1 i 2 pobedjuje ista ruta. SD je 10–26 s, a ta ruta je u
  proseku preko 2.000 s brza od druge dve, pa kazna za rizik ne menja redosled. Razlike izmedju
  scenarija su male jer simulator menja samo raspored ucesnika. Uticaj λ se
  zato vidi samo na vestackim primerima.

![Funkcija cilja, duza tura](../results/figures/optimization_popularity_objective.png)

![Provera u simulatoru, duza tura](../results/figures/optimization_popularity_evaluation.png)

**Podaci.** Koriscen je izvod OpenStreetMap-a za centar (44,780–44,838 N,
20,430–20,500 E, stanje od 24. 7. 2026, 49.329 cvorova i 57.135 segmenata), a ne
referentni timski snimak cele mreze. Koordinate znamenitosti su iz
`src/prepare_data.py` i `docs/HPC_SPREMNOST.md`. Zato ove brojeve ne treba
direktno porediti sa rezultatima iz `HPC_SPREMNOST.md`. Pre zavrsnog izvestaja
kampanje treba ponoviti na timskom snimku.

## Ogranicenja

- `matrix` racuna hod brzinom 1,35 m/s, a turisti u simulatoru u proseku hodaju
  1,15 m/s. Zato je vreme u simulatoru oko 17 % duze nego u matricama. To vazi za
  sve rute, pa ne menja njihov poredak.
- `matrix` za svaki scenario bira najbolji put uz poznatu guzvu tog scenarija.
  Stvarni turista je ne zna unapred, pa su vremena iz matrica donekle
  optimisticna. Zato se rute na kraju proveravaju u simulatoru.
- Vreme deonice ne zavisi od doba dana kada turista na nju stigne.
- Vreme posete ne ulazi u J, jer je isto za svaki redosled. Redovi na ulazu u
  znamenitosti nisu modelovani.
- SD je procenjena iz ogranicenog broja scenarija. Sa deset scenarija je gruba
  procena.
- Egzaktna metoda je ogranicena na `exact_max_stops` medjulokacija, jer n! brzo raste.
