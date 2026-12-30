# Smart Belgrade: audit i plan razvoja

## Audit postojećeg stanja

### Stvarno implementirano

- `src/belgrade/` učitava kompletnu OSM mrežu, poštuje smer i dozvoljeni mod,
  rutira A* algoritmom i simulira automobile, bicikle i pešake.
- Vozila imaju diskretne trake, ograničenu brzinu, ubrzanje/kočenje, praćenje
  prethodnika, zaustavljanje na crveno i konzervativnu rezervaciju čvora.
- Pešaci koriste pešački dozvoljene veze i postojeći ORCA modul.
- `src/intersection/` detaljno simulira jednu četvorokraku raskrsnicu sa
  skretanjima, konfliktnom zonom, signalima i RVO2 ranjivim učesnicima.
- `src/sim/CitySim` već ima poseban pešačko-turistički model sa POI planovima,
  gustinom i rutiranjem koje može da izbegava gužvu.
- Fiksan seed, fiksni korak, OpenMP i CTest osnova već postoje.

### Pojednostavljenja koja ostaju eksplicitna

- OSM uglavnom nema stvarne signalne planove; gradski ciklusi su sintetički.
- Gradska vozila ne menjaju traku. Bicikli imaju posebne parametre, ali koriste
  isti uzdužni model veze kao vozila kada nema izdvojene biciklističke veze.
- Geometrija trotoara i prelaza zavisi od dostupnih OSM oznaka. Simulator ne
  izmišlja infrastrukturu koja ne postoji u ulaznim podacima.
- Lokalni kontroler Palate nauke i gradski model nisu geometrijski ekvivalentni
  SUMO modelu niti kalibrisana saobraćajna prognoza.

### Konkretne praznine pronađene u kodu

1. Gradska mreža i A* su bili privatni detalji jednog `.cpp` fajla, pa budući
   optimizator nije imao stabilan API za upit rute ili zatvaranje veze.
2. Nisu postojale metrike po vezi: prolazi, vreme putovanja, čekanje, red i
   modalna zauzetost.
3. `red_violations` je postojao u rezultatu, ali nije postojao detaljan izveštaj
   o zaustavljanjima i čekanju.
4. Turisti iz `CitySim` nisu bili dostupni u full-city multimodalnom scenariju.
5. Predaja na gradskom čvoru bila je implicitna promena indeksa veze, bez
   javnog zapisa ulaza/izlaza koji se može testirati i kasnije zameniti detaljnim
   kontrolerom raskrsnice.
6. Full-city test je proveravao mapu i smoke pokretanje, ali ne javni routing
   API, zatvaranja, konzervaciju predaje i reproduktivnost izlaza.

## Plan po fazama i fajlovima

### Faza 1 — audit

- Ovaj dokument i ažuriranje `docs/ARHITEKTURA_BEOGRAD.md`.
- Bez promene postojećih benchmark rezultata.

### Faza 2 — ispravnost jezgra

- `src/belgrade/belgrade_sim.hpp/.cpp`: javni tipizovani mrežni/routing API,
  zatvorene veze, centralni obuhvat, čekanje i metrike po vezi.
- `src/sim/main.cpp`: učitavanje novih opcionih parametara.
- `tests/data/`: mala deterministička multimodalna mreža.
- `tests/tests.cpp`: smer, mod, zatvaranje, signali i reproduktivnost.

### Faza 3 — gradska/lokalna raskrsnica

- Eksplicitni `IntersectionTransferController` u gradskom modulu. On jedini
  odobrava prelaz agentu sa ulazne na izlaznu vezu i emituje transfer zapis.
- Prva ograničena integracija koristi signalni čvor kod Palate nauke i
  konzervativnu rezervaciju; detaljna lokalna geometrija ostaje zaseban nivo.

### Faza 4 — turistički interfejsi

- Javni `RouteRequest/RoutePlan`, `EdgeObservation` i sekvencijalni
  `TouristItinerary`.
- CSV metrike po vezi pogodne za buduće Dijkstra/A*/TSP eksperimente.
- Katalog znamenitosti označen kao kuriran skup približnih koordinata, a ne
  podatak preuzet iz OSM-a.

### Faza 5 — validacija i demonstracija

- `configs/belgrade_central.yaml`: brz detaljan scenario centra.
- Vizuelizacija: turisti, stanje semafora, redovi, legenda i interaktivni zum.
- Build i svi testovi na Windows/MSVC; dokumentovanje stvarnih ograničenja.

## Poreklo koncepata

Lane-based veze, modalne dozvole, signalne faze i metrike toka koriste SUMO
samo kao arhitektonsku inspiraciju. Nije kopiran SUMO kod i ne tvrdi se
formalna ekvivalentnost, validacija ili saobraćajno-inženjerska tačnost.
