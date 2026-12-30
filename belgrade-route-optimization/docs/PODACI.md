# Podaci

Folder `data/` ne ide na GitHub. Ovako se pravi od nule:


## Podaci za simulator celog grada

Glavni režim `crowdless belgrade` koristi multimodalnu mrežu u administrativnoj granici Grada Beograda. Izvor je [OpenStreetMap](https://www.openstreetmap.org/copyright) preko [Geofabrik izvoda za Srbiju](https://download.geofabrik.de/europe/serbia.html), a obuhvat je [OSM relacija 1677007](https://www.openstreetmap.org/relation/1677007). Podaci OpenStreetMap-a su pod licencom ODbL.

- Iz timske distribucije simulatora raspakuj sadržaj `data/` u lokalni checkout. Time dobijaš isti snimak mreže, kataloge i scenario raskrsnice koji su korišćeni za testove.
- `data/belgrade/` sadrži `nodes.csv`, `roads.csv`, `metadata.txt` i katalog `attractions_tourist.csv` za turističke scenarije. Referentni snimak ima 671.118 čvorova, 707.773 izvorna segmenta i 1.910 semaforskih čvorova.
- `data/palata_nauke/` sadrži scenario raskrsnice, GeoJSON podlogu i Overpass izvod. `data/processed/` i `data/raw/pois.csv` koristi raniji centralni model; priprema je opisana ispod.
- Dolasci i brzine učesnika, trajanja poseta i signalne faze su parametri simulatora. To su sintetičke pretpostavke, ne mereni podaci o gužvi.

Ako želiš da generišeš gradsku mrežu iz drugog OSM snimka, preuzmi PBF za Srbiju i iz korena projekta pokreni:

```bash
python -m pip install osmium shapely
python tools/prepare_belgrade_osm.py data/raw/serbia-latest.osm.pbf data/belgrade
```

Ova skripta pravi mrežu i metapodatke. Katalog znamenitosti i scenario raskrsnice su posebni ulazi iz timske distribucije. Noviji OSM izvod može promeniti geometriju, brojeve čvorova i identifikatore deonica. Za referentne testove koji proveravaju tačne brojeve koristi originalni snimak.

## 1. Ulice centra Beograda (OpenStreetMap)

Izvor: OpenStreetMap (© OpenStreetMap contributors, licenca ODbL), preuzeto preko Overpass API-ja.
Obuhvat: od Slavije i Hrama Svetog Save do Kalemegdana, i od Save do Dorćola i Tašmajdana
(bbox 44.795–44.832 N, 20.430–20.482 E; za ceo grad vidi Plan B). Preuzimaju se sve ulice i staze kojima se može pešačiti.

```bash
mkdir -p data/raw
curl -A "CrowdLessBelgrade/1.0 (student HPC project)" -o data/raw/centar.json --data-urlencode 'data=[out:json][timeout:180];way["highway"~"^(footway|pedestrian|path|steps|living_street|residential|tertiary|secondary|primary|unclassified|service|trunk)$"](44.795,20.430,44.832,20.482);out geom;' https://overpass-api.de/api/interpreter
```

Overpass server odbija zahteve bez `-A` (User-Agent) greškom 406, a kada je preopterećen vraća 502 ili HTML stranicu. Tada probaj rezervne servere (`https://overpass.kumi.systems/api/interpreter`, `https://maps.mail.ru/osm/tools/overpass/api/interpreter`) ili Plan B.

### Plan B: Geofabrik (ne zavisi od Overpass-a)

```bash
sudo apt install -y osmium-tool wget
wget -P data/raw https://download.geofabrik.de/europe/serbia-latest.osm.pbf        # cela Srbija, ~200 MB
# ceo Beograd (gradsko područje: Zemun, Novi Beograd ... Rakovica, Zvezdara); za samo centar: -b 20.430,44.795,20.482,44.832
osmium extract -b 20.33,44.74,20.55,44.88 data/raw/serbia-latest.osm.pbf -o data/raw/beograd.osm.pbf --overwrite
osmium tags-filter data/raw/beograd.osm.pbf w/highway -o data/raw/beograd-highways.osm.pbf --overwrite
osmium export data/raw/beograd-highways.osm.pbf --geometry-types=linestring -o data/raw/beograd.geojson --overwrite
python3 src/prepare_data.py geojson data/raw/beograd.geojson
```

## 2. Obrada

```bash
python3 src/prepare_data.py osm data/raw/centar.json
```

Rezultat:
- `data/processed/nodes.csv`: čvorovi mreže (`id,lat,lon`);
- `data/processed/edges.csv`: deonice (`u,v,length_m,width_m,highway,name`). Širina za hodanje se procenjuje po tipu ulice (tabela `WIDTH` u skripti, pretpostavka). Zadržava se samo najveća povezana komponenta;
- `data/raw/pois.csv`: katalog znamenitosti (koordinate su približne; trajanje posete, kapacitet i popularnost su pretpostavke).

## 3. Mapa za prozor: zgrade, parkovi, voda (opciono)

Simulacija koristi samo ulice. Prozor uživo (`crowdless_viewer`) može ispod pešaka da nacrta i zgrade sa senkama, parkove, šume, reke i trgove, kao na situacionom planu. Pravi se iz istog Geofabrik izvoda kao u Planu B:

```bash
osmium tags-filter data/raw/beograd.osm.pbf wa/building wa/leisure wa/natural=water,wood,scrub \
    wa/waterway=riverbank wa/place=square wa/highway=pedestrian \
    wa/landuse=forest,grass,meadow,recreation_ground,village_green,cemetery,allotments,reservoir,basin \
    -o data/raw/beograd-areas.osm.pbf --overwrite
osmium export data/raw/beograd-areas.osm.pbf --geometry-types=polygon -f geojsonseq \
    -o data/raw/beograd-areas.geojsonseq --overwrite
python3 src/prepare_data.py areas data/raw/beograd-areas.geojsonseq
```

Rezultat je `data/processed/areas.csv` (jedan poligon po redu: vrsta, broj spratova, prstenovi). Visina zgrade za senku je `building:levels` iz OSM-a, a kad ga nema, pretpostavka je 4 sprata (1.5 za kuće i garaže). Format `geojsonseq` se čita red po red, pa ni ceo Beograd ne pravi problem sa memorijom. Bez ovog fajla prozor crta samo ulice i drvorede.

## Testna mreža (bez interneta)

```bash
python3 src/prepare_data.py testgrid
```

Pravi veštačku mrežu 14 × 14 ulica oko centra, sa jednom širokom pešačkom ulicom. Služi za testove i razvoj.
