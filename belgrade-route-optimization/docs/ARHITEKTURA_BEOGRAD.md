# Arhitektura sopstvenog Smart Belgrade simulatora

## Granica sistema

Ovo je naš mikroskopski simulator napisan u C++17. SUMO kod nije ugrađen u
projekat. OpenStreetMap daje samo ulazne geometrijske i saobraćajne podatke,
RVO2 služi za poređenje, a ugrađeni ORCA modul vodi lokalno izbegavanje
pešaka. Glavna implementacija je u `src/belgrade/belgrade_sim.cpp`.

## Podaci

`tools/prepare_belgrade_osm.py` iz Geofabrik Serbia PBF-a pronalazi OSM
administrativnu relaciju 1677007 (`Grad Beograd`, admin_level 6), a zatim
izdvaja samo relevantne puteve i čvorove unutar poligona. Završna aplikacija
učitava već pripremljene `data/belgrade/nodes.csv` i `roads.csv`; korisniku
nisu potrebni PBF, pyosmium ili Shapely.

Za svaki segment čuvaju se smer, broj traka, ograničenje brzine, dozvoljeni
modovi, tip i naziv ulice. Dvosmerni segmenti se pri učitavanju pretvaraju u
dve usmerene veze. Mreža se čuva kao CSR susedstvo radi male potrošnje
memorije i brzog sekvencijalnog čitanja.

## Rutiranje

Za svaki mod se paralelno generiše skup putnih šablona. A* koristi stvarnu
dužinu ili procenjeno vreme segmenta kao cenu. `congestion_aware_time` koristi
prethodno snimljeno, modalno odvojeno kašnjenje po vezi (`load_congestion_delays`);
bez tog CSV ulaza konfiguracija se odbija.
Automobili, biciklisti i pešaci mogu koristiti samo veze koje dozvoljavaju
njihov mod. Agenti dele geometrijske putne šablone, ali imaju različito vreme
polaska i željenu brzinu.

`BelgradeNetwork` sada izlaže stabilan javni upit `RouteRequest -> RoutePlan`.
`run_belgrade(network, config)` pokreće simulaciju nad već učitanom mrežom,
koja se samo čita, pa uzastopna kontrolisana pokretanja ne moraju ponovo da
učitavaju mapu. Nova HPC paralelizacija i Monte Carlo izvršavanje nisu deo ove
faze.
Upit prihvata mod, preferenciju, skup zatvorenih usmerenih veza i opcione
opažene troškove. Rezultat sadrži ID-jeve veza, dužinu, slobodno i procenjeno
vreme prolaska, pa budući optimizator ne mora da zna
unutrašnji CSR raspored.

## Automobili i biciklisti

Vozilo ima trenutnu usmerenu vezu, traku, položaj duž veze i brzinu. U svakom
koraku:

1. agenti se grupišu i sortiraju po vezi, traci i uzdužnom položaju;
2. računa se rastojanje do vozila ispred;
3. brzina se ograničava ograničenjem puta, bezbednim razmakom i semaforom;
4. ubrzanje i kočenje su ograničeni;
5. prelazak na sledeću vezu je dozvoljen samo ako je signal zelen, raskrsnički
   čvor nije rezervisan i početak sledeće trake je slobodan;
6. završna projekcija garantuje da vozila u istoj traci ne mogu da se preklapaju.

Biciklisti koriste isti diskretni model veze i trake, ali manju brzinu,
ubrzanje, kočenje i dimenzije.

## Pešaci

Pešak prati A* putanju po vezama koje dopuštaju hodanje. Njegova željena
brzina je usmerena ka narednom čvoru, a ORCA bira bezbednu lokalnu brzinu u
odnosu na druge pešake. Na signalizovanom čvoru pešak čeka isključivu pešačku
fazu.

## Semafori i konflikti

Svaki OSM semaforski čvor koristi deterministički ciklus od 75 sekundi:

- 25 s sever–jug;
- 3 s clearance;
- 25 s istok–zapad;
- 3 s clearance;
- 13 s samo pešaci;
- 6 s završni clearance.

Čvorovi imaju deterministički fazni pomak da cela mreža ne menja signal
istovremeno. Zelene faze vozila i pešaka se nikada ne preklapaju. Za čvorove
bez semafora konzervativna rezervacija dopušta najviše jedan novi ulazak po
simulacionom koraku.

## HPC deo

OpenMP se koristi za nezavisne A* proračune, računanje novih brzina vozila i
ORCA agente. Staro stanje se čita paralelno, a prelazi između veza se potvrđuju
deterministički. Benchmark `configs/belgrade_bench.yaml` koristi 11.000 agenata.
Izmereno vreme simulacionog dela: 3,62 s sa jednom niti i 1,00 s sa osam niti.

## Poznata ograničenja

- OSM uglavnom ne sadrži stvarna trajanja semafora, pa su ciklusi sintetički.
- Potražnja i odredišta su nasumični; nisu kalibrisani brojanjem saobraćaja.
- Vozila ne menjaju traku i nemaju parkiranje, autobuse ili tramvaje.
- Pešačke veze predstavljaju topologiju OSM-a; model nema socijalne grupe.
- Rezervacija čvora je konzervativna i može potceniti propusnost velikih
  raskrsnica.

Prelaz sa ulazne na izlaznu gradsku vezu prolazi kroz
`IntersectionTransferController`. Gradski simulator i dalje jedini poseduje
stanje agenta; kontroler samo odobrava transfer, čuva isti ID i sprečava dva
konfliktna ulaza u isti čvor tokom koraka. Ovo je namerno ograničena prva
integracija. Detaljna geometrija skretanja iz `src/intersection/` još nije
automatski generisana za sve gradske čvorove.
Deterministički test propušta isti ID automobila, bicikla i pešaka kroz dva
uzastopna kontrolisana čvora, uključujući odbijanje na crveno i konfliktnoj
rezervaciji. To potvrđuje ograničeni adapter, ne punu mikroskopsku integraciju
svih beogradskih raskrsnica.

## Turisti i metrike

Turista je walking ili cycling agent sa eksplicitnim startom, uređenom listom
znamenitosti i opcionim krajem. Walking koristi ORCA, a cycling diskretni model
veze. Agent prelazi na narednu tačku tek po dolasku i isteku posete.
`tourist_metrics.csv` čuva ID, mod, indeks cilja, broj poseta, vremena,
završetak i razlog nepotpunog itinerara. Katalog se mapira na najbliži modalno
pristupačan OSM čvor; nedostupna etapa daje jasnu grešku.

Za svaku korišćenu vezu `edge_metrics.csv` sadrži broj modalnih prolazaka,
prosečno vreme, čekanje, maksimalnu zauzetost i red, kao i zatvaranje. To su
simulacione procene za buduće rutiranje, ne empirijski izmereni protoci.
`congestion_snapshots.csv` dodaje timestamp/interval, modalne gustine,
procenjena vremena po modu, trenutnu srednju brzinu, modalna čekanja, signalno
kašnjenje i zatvaranje. Automobilska gustina se ne dodaje pešačkom trošku bez
eksplicitnog opaženog vremena pešačke veze.
- Model je prikladan za HPC eksperiment i poređenje scenarija, ali bez
  kalibracije nije saobraćajno-inženjerska prognoza.
- SUMO je korišćen samo kao konceptualna referenca za razdvajanje mreže,
  kontrolera i metrika; SUMO kod nije kopiran niti se tvrdi ekvivalentnost.
