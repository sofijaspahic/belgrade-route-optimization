# Šta nedostaje za pravi Smart Belgrade simulator

## Šta je sada spojeno

CrowdLess i Smart Belgrade raskrsnica sada su jedan CMake projekat i jedan
izvršni program. Komanda `crowdless intersection` pokreće lokalni multimodalni
scenario kod Palate nauke, zapisuje CSV izlaz za dalju analizu i koristi
OSM/GeoJSON podlogu. U isti CTest skup uključeni su testovi za sudare, crveno
svetlo, pešačke prelaze, skretanja, završetak svih putanja i integritet realnih
map podataka.

Automobili imaju definisane trake i krive skretanja, zaustavne linije,
ubrzanje/kočenje, bezbedno odstojanje i rezervaciju konfliktne zone. Pešaci i
biciklisti čekaju svoju fazu, kreću se označenim prelazima i koriste RVO2 za
lokalno izbegavanje. Signalni plan ima tri međusobno isključive zelene faze i
all-red intervale.

## Glavna preostala arhitektonska praznina

Full-city simulator sada vodi sva tri moda i turiste na istoj mreži, a svaki
prelaz sa ulazne na izlaznu vezu prolazi kroz testirani
`IntersectionTransferController` uz očuvan ID i simulaciono vreme. To je
funkcionalna ograničena integracija, ali lokalni kontroler još ne dobija
geometriju konkretnih traka i konfliktnih krivih automatski iz svakog OSM
čvora. Zato detaljna Palata nauke ostaje validacioni model, a ne kontroler svih
1.910 gradskih semafora.

## Podaci u dostavljenom ZIP-u

Arhiva sada sadrži pripremljenu punu mrežu u `data/belgrade/`, centralni
scenario, kurirani katalog znamenitosti i malu test mrežu. Stari `CitySim`
format `data/processed/` ostaje samo za ranije pešačke eksperimente. Windows
provera i dalje koristi `WITH_VIEWER=OFF`; full-city prikaz radi kroz uključenu
Python vizuelizaciju bez mrežnog preuzimanja raylib-a.

## Šta treba uraditi pre širenja na više raskrsnica

1. **Multimodalni graf.** Sadašnji `StreetGraph` tretira ulice kao dvosmerne
   pešačke veze. Potrebni su odvojeni grafovi ili tipizovane veze za trotoare,
   biciklističke staze i svaku kolovoznu traku, uključujući jednosmernost,
   dozvoljena skretanja i konektore kroz raskrsnicu.
2. **Uvoz saobraćajne semantike.** `prepare_data.py` treba da čita OSM oznake
   `lanes`, `oneway`, `turn:lanes`, `maxspeed`, `cycleway`, `crossing`,
   `traffic_signals` i ograničenja skretanja. OSM obično nema stvarna trajanja
   signalnih faza, pa njih treba uneti iz posebne konfiguracije ili merenja.
3. **Globalno-lokalni adapter.** Potrebno je automatski generisati prilaze,
   stop-linije, prelaze, konfliktne poligone i putanje skretanja iz geometrije
   svakog čvora, umesto ručno podešenih konstanti za jednu raskrsnicu.
4. **Jedinstven životni ciklus agenata.** Spawning, ID-jevi, vreme, koordinate,
   metrike i izlaz moraju biti zajednički za `CitySim` i lokalni kontroler kako
   ne bi bilo duplih ili nestalih agenata na granici modela.
5. **Gradski model vozila.** Van raskrsnice nedostaju praćenje trake, promene
   trake, redovi, ograničenja brzine, raskrsnice bez semafora, parkiranje i
   poreklo–odredište za automobile. ORCA nije odgovarajući osnovni model za
   automobile; treba zadržati kinematiku i model praćenja vozila.
6. **Biciklistička pravila.** Trenutni biciklisti prelaze kao ranjivi korisnici.
   Za grad treba razlikovati vožnju kolovozom, biciklističkom stazom i prelazak
   raskrsnice, sa pravilima prvenstva za svaki slučaj.
7. **Kalibracija.** Potrebni su realni protoci po pravcima i dobu dana,
   izmerena trajanja faza, raspodela brzina i dužine redova. Bez toga rezultat
   pokazuje ponašanje modela, ali nije prognoza stvarnog saobraćaja.
8. **Jedinstveni viewer.** Postojeći raylib viewer ne crta automobile,
   semafore, trake ni lokalne konfliktne zone. CSV Python prikaz radi za jednu
   raskrsnicu, ali za rad uživo treba dodati te slojeve u viewer.
9. **Širi testovi.** Treba dodati testove predaje agenata između globalnog i
   lokalnog modela, zabrane skretanja, jednosmernih ulica, zastoja/deadlock-a,
   determinističnosti za više raskrsnica i testove opterećenja.
10. **HPC paralelizacija.** Pešački ORCA je paralelan, ali logika vozila i
    arbitraža konfliktnih zona nisu. Za više raskrsnica je prirodna podela po
    nezavisnim raskrsnicama, uz sinhronizaciju samo na njihovim granicama.

## Preporučen redosled rada

Prvi sledeći milestone treba da bude jedna mala mreža sa dve povezane
raskrsnice: tipizovan lane/sidewalk graf, `IntersectionNode` adapter i jedan
zajednički viewer. Tek kada agent bez gubitka prođe deonica → raskrsnica →
deonica, ima smisla automatski uvoziti veći deo Beograda i raditi HPC merenja.

## Poznata ograničenja sadašnjeg modela

Putanje i dimenzije raskrsnice su prilagođene konkretnoj lokaciji, ali nisu
geodetski izvedene do nivoa svake stvarne trake. Konfliktna zona koristi
konzervativnu rezervaciju jednog vozila, pa je bezbedna ali smanjuje propusnu
moć. Pešaci nemaju grupno ponašanje, pogled/reakciju ni socijalne preferencije,
a biciklisti nemaju punu dinamiku dvotočkaša. Ove aproksimacije su prikladne za
HPC demonstrator i proveru bezbednosnih pravila, ali ne za inženjersku procenu
kapaciteta raskrsnice bez kalibracije.
