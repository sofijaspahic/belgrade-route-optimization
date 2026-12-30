# Konfiguracija populacije i simulacije

Sve vrednosti se učitavaju pri pokretanju. Promena YAML fajla ne zahteva novo
prevođenje C++ projekta.

## Osnovne sekcije

```yaml
simulation:
  duration_seconds: 600
  time_step_seconds: 0.25
  seed: 202

population:
  mode: dynamic                 # initial ili dynamic
  traffic_demand: normal        # low, normal, heavy ili custom
  demand_multiplier: 1.0       # koristi se za custom
  cars: 350
  bicycles: 100
  pedestrians: 500
  tourists: 50
```

Brojevi predstavljaju maksimalan broj agenata koji scenario može generisati.
U `initial` režimu svi su generisani u trenutku 0. Ako je tačka pojavljivanja
zauzeta, agent bezbedno čeka ulazak i nije aktivan. U `dynamic` režimu vreme
sledećeg dolaska dobija se iz determinističke eksponencijalne raspodele.

`low`, `normal` i `heavy` množe stope dolazaka sa 0,65, 1,0 i 1,6. Za `custom`
se koristi `demand_multiplier`.

```yaml
  arrival_rates_per_minute:
    cars: 35
    bicycles: 10
    pedestrians: 50
    tourists: 5
```

Ako je stopa 0, simulator izvodi podrazumevanu stopu iz maksimalnog broja i
trajanja scenarija.

## Brzine

Svaki mod ima zasebnu ograničenu normalnu raspodelu:

```yaml
  speed_mps:
    cars:
      mean: 12.0
      stddev: 1.2
      min: 6.0
      max: 16.7
```

Ista četiri polja postoje za `bicycles`, `pedestrians` i `tourists`.

## Spawn, odredišta i zatvaranja

Prazna lista bira determinističke nasumične, modalno dozvoljene čvorove:

```yaml
  spawn_nodes:
    cars: []
    bicycles: []
    pedestrians: []
    tourists: []
  destination_nodes:
    cars: []
    bicycles: []
    pedestrians: []
    tourists: []

belgrade:
  center_lat: 44.8082337
  center_lon: 20.4638175
  center_radius_m: 3000
  closed_edges: [123, 456]
```

`center_radius_m` ograničava i simulirane nasumične rute i vizuelno učitanu
mrežu. Preporuka za laptop je 3000–5000 m; vrednost 0 učitava ceo Grad Beograd.

Ako se navedu ID-jevi, nevažeći ili modalno nedozvoljeni spawn čvorovi se
odbijaju jasnom greškom. Ruta nikada ne koristi zatvorenu vezu. Turistički
spawn se povezuje sa prvom znamenitošću, a opciono turističko odredište sa
poslednjom.

## Semafori

```yaml
traffic_lights:
  north_south_green_seconds: 25
  clearance_after_ns_seconds: 3
  east_west_green_seconds: 25
  clearance_after_ew_seconds: 3
  pedestrian_green_seconds: 13
  final_clearance_seconds: 6
  stagger_by_node: true
```

Faze su sintetičke i konfigurabilne; nisu predstavljene kao stvarno izmereni
planovi Grada Beograda.

## Turistički itinerar

```yaml
data:
  attractions: data/belgrade/attractions_tourist.csv

tourist_itinerary:
  start: Republic Square
  attractions: [Skadarlija, Tašmajdan, Nikola Tesla Museum]
  end: Saint Sava Temple
  mode: walking
  preference: shortest_distance
  order: predefined
  visit_duration_seconds: 15
  congestion_metrics: ""

metrics:
  snapshot_interval_seconds: 60
```

`end: ""` znači da nema dodatnog kraja. Mod je `walking` ili `cycling`.
Preferencija je `shortest_distance`, `shortest_time` ili
`congestion_aware_time`; poslednja zahteva `congestion_metrics` sa putanjom do
`congestion_snapshots.csv` iz prethodnog pokretanja (ovom verzijom simulatora).
Iz njega se čita prosečno kašnjenje **samo za mod turiste** (kolone
`pedestrian_traversals`/`pedestrian_delay_s` ili `bicycle_*`), ponderisano
brojem prolazaka kroz sve intervale. Opciono
`congestion_window_s: [od, do]` ograničava intervale (npr. `[0, 1800]`).
Cena veze je `slobodan_protok + n/(n+1) · kašnjenje`, pa jedno opažanje ne
dominira. Veze bez opažanja koriste slobodan protok.
`visit_duration_seconds: -1` koristi katalog, dok je nula dozvoljena za test.

`time_step_seconds` je numerički korak modela, a ne brzina animacije. Dozvoljen
opseg je **0,05–0,50 s**; preporučena vrednost je `0.25`. Veća vrednost (na
primer 20 s) se odbija jer bi preskakala semaforske faze, kratke veze i
bezbedno kočenje.

Imena se biraju iz kataloga i mapiraju na najbliži čvor koji dozvoljava mod.
Nepoznata lokacija, zatvorena etapa ili nedostupan cilj daju čitljivu grešku.
`order: optimized` se namerno odbija jer TSP/HPC optimizacija pripada narednoj
fazi.

`tourist_metrics.csv` odvaja završene, delimične i negenerisane itinerare.
Razlozi `simulation_ended_before_first_attraction` i
`simulation_ended_with_partial_itinerary` nisu neuspeh rutiranja.

`congestion_snapshots.csv` koristi sekunde, metre, m/s i agente/km (automobili
po traci). Gustine automobila, bicikala i pešaka ostaju odvojene. Red sa
`time_s = t` opisuje interval `(t − interval_s, t]`:

- `car/bicycle/pedestrian_traversals`: broj završenih prolazaka veze u intervalu;
- `car/bicycle/pedestrian_delay_s`: prosečno kašnjenje po prolasku u odnosu na
  sopstvenu željenu brzinu agenta (semafori, redovi, gužva); vreme posete
  znamenitosti se ne računa;
- `estimated_*_s`: slobodan protok + to kašnjenje (ranije samo slobodan protok);
- `*_wait_s` i `signal_delay_s`: čekanje u tom intervalu (ranije kumulativno od
  početka simulacije).

Poslednji, nepotpun interval se upisuje na kraju simulacije.

## Headless režim

`crowdless belgrade <config> --headless` ne piše `trajectories.csv` (najveći
izlaz). Na centralnom scenariju simulacija traje oko 1,5 s umesto 2,7 s.
Ostali CSV fajlovi se pišu normalno. U C++ API-ju prazna putanja u
`BelgradeConfig` isključuje odgovarajući fajl, a
`keep_snapshots_in_memory = false` ne čuva snimke u `BelgradeResult`.
Isto je dostupno u panelu i kroz `START_SCENARIO.ps1 -Headless`; tada se
vizualizacija ne otvara.

## Population izlaz

Svako pokretanje pravi `population_metrics.csv` sa kolonama:

- `configured`: maksimalno traženo u YAML-u;
- `generated`: agenti čije je vreme dolaska nastupilo;
- `active`: trenutno prisutni na mreži na kraju simulacije;
- `waiting_to_enter`: generisani, ali čekaju slobodan validan spawn;
- `peak_active`: najveći istovremeno aktivan broj;
- `completed`: završili celu rutu/itinerar;
- `removed`: napustili mrežu; trenutno jednako `completed` jer se agenti ne
  uklanjaju iz drugih razloga.

Važi identitet `generated = active + waiting_to_enter + removed`.

## Preseti i pokretanje

Najjednostavnije je dvokliknuti `PODESI_I_POKRENI.bat`. Windows panel omogućava
izbor preseta, menjanje svih podržanih vrednosti, čuvanje novog YAML-a i
pokretanje simulacije sa vizualizacijom. Originalni preset se ne prepisuje:
panel predlaže ime sa nastavkom `_custom`. Za samo čuvanje koristi se dugme
**Sačuvaj YAML**, a build se izvršava samo kada je uključena odgovarajuća opcija
ili izvršni fajl još ne postoji.

Ako izlazni folder već sadrži rezultate, panel traži potvrdu pre prepisivanja.
Naziv foldera je uvek `results/outputs/<ime_scenarija>`.

Vizualizacija u naslovu prikazuje ime scenarija i odvojeno broji sve aktivne
agente u simulaciji i one koji su trenutno vidljivi u zumiranom kadru. CSV
stride preskače vremenske snimke, ali ne uklanja agente iz snimljenog frejma.

```powershell
.\POKRENI_SCENARIO.bat configs\belgrade_small.yaml
.\POKRENI_SCENARIO.bat configs\belgrade_medium.yaml
.\POKRENI_SCENARIO.bat configs\belgrade_large.yaml
```

Bez argumenta se pokreće mali scenario. Za headless pokretanje već izgrađenog
programa:

```powershell
.\bin\crowdless.exe belgrade configs\belgrade_medium.yaml --root . --threads 4
```

`START_WINDOWS.ps1` automatski bira kratak build direktorijum u korisničkom
`AppData` i kopira završni executable u `bin`. Zato projekat može biti
raspakovan i u dubokoj putanji bez CMake `CMAKE_OBJECT_PATH_MAX` greške.

## Novi ključevi (HPC spremnost, decembar 2026)

Detaljno obrazloženje i provera su u `docs/HPC_SPREMNOST.md`.

```yaml
pedestrian_flow:                # veza brzina-gustina za pešake (Weidmann 1993)
  enabled: true                 # false = samo ORCA, kao ranije
  model: weidmann
  gamma: 1.913                  # 1/m^2
  jam_density_per_m2: 5.4
  minimum_speed_factor: 0.05    # donja granica faktora brzine (prepunjen segment se polako prazni)
  minimum_area_length_m: 5      # kratki OSM segmenti se računaju kao najmanje ovoliko dugi
  default_width_m: 3.0          # širina za tipove ulica koji nisu u tabeli
  width_m: {pedestrian: 10.0, footway: 2.0}   # izmene podrazumevanih širina po OSM tipu

belgrade:
  pedestrians_ignore_oneway: true            # OSM oneway važi za vozila; pešaci idu u oba smera
  background_routes_in_main_component: true  # nasumični poceci/ciljevi samo u glavnoj povezanoj mreži

tourist_itinerary:
  congestion_metrics: results/outputs/hpc/central_train/congestion_snapshots.csv
  congestion_window_s: [0, 3600]             # opcionalno: koji deo snimka se koristi
  congestion_input_policy: historical        # historical (podrazumevano) ili oracle

output:
  run_summary: results/outputs/<ime>/run_summary.json   # podrazumevano pored population_metrics.csv
  matrix: results/outputs/<ime>/attraction_matrix.csv   # za komandu `crowdless matrix`
```

`historical` odbija troškove gužve napravljene istim seed-om kao tekući run
(ruta bi videla sopstvenu budućnost). `oracle` to dozvoljava kao izričito
označenu gornju granicu.

YAML mape u jednom redu (`{mean: 1.5, stddev: 0}`) sada se ispravno čitaju.
Ranije su se tiho ignorisale i koristile su se podrazumevane vrednosti.
