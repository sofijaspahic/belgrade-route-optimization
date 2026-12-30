# Kako simulator radi (arhitektura)

Ovaj dokument prati kod fajl po fajl, redom kojim se čita. Kod je na engleskom, a objašnjenja na srpskom.

## Pregled: dva nivoa u svakom koraku

```
                    svaki korak (dt = 0.25 s)
 ┌──────────────────────────────────────────────────────────────┐
 │ city.cpp   STRATEŠKI NIVO: kuda agent ide                    │
 │   - novi agenti se pojavljuju (Poisson)                      │
 │   - svaki agent: "idi ka sledećem čvoru rute" -> željena brzina
 │   - stigao do znamenitosti? -> poseta (agent nestaje iz gužve)
 │   - svakih 60 s (crowd_aware): nove rute po izmerenoj gustini │
 ├──────────────────────────────────────────────────────────────┤
 │ crowd.cpp  OPERATIVNI NIVO: kako agent hoda (ORCA)           │
 │   1. prostorno heširanje: ko je kome sused                   │
 │   2. za svakog agenta, PARALELNO: ORCA -> nova brzina         │
 │   3. pomeri sve agente: pozicija += brzina · dt              │
 └──────────────────────────────────────────────────────────────┘
```

Ista podela postoji i u RVO2: RVO2 radi samo donji nivo, a "kuda ide" određuje korisnik biblioteke. Mi imamo oba nivoa, i donji je naša sopstvena implementacija.

---

## `geometry.hpp`: 2D vektori
`Vec2` sa sabiranjem, množenjem, `dot` (skalarni proizvod) i `det` (2D vektorski proizvod; pozitivan ako je drugi vektor levo od prvog). `Projection` pretvara geografske koordinate (lat, lon) u metre oko centra Beograda. To je ravna aproksimacija, za grad dovoljno tačna.

## `yaml.*`: konfiguracije
Mali čitač YAML-a: mape po uvlačenju, liste `[a, b]` i liste mapa (`- name: ...`). Pristup je `cfg["crowd"]["dt"].num(0.25)`, gde je drugi broj podrazumevana vrednost ako ključ ne postoji.

## `orca.*`: srce mimoilaženja

Za svakog suseda *j* agent *i* računa **polu-ravan dozvoljenih brzina** (`OrcaLine`): skup brzina sa kojima se neće sudariti sa *j* u narednih `time_horizon` sekundi, uz pretpostavku da *j* preuzima pola odgovornosti (zato *reciprocal*).

`orca_agent_line` ima tri slučaja:
1. **daleko, sudar tek posle τ:** granica je na "odsečenom krugu" čiji je centar `rel_pos/τ`;
2. **sudar pre τ:** granica je na jednom od dva kraka konusa (levi ili desni, zavisno od `det`);
3. **već se preklapaju:** razdvajaju se u jednom koraku (`dt` umesto τ).

Na kraju je `line.point = vel_i + u/2`, gde je `u` najmanja promena brzine koja izlazi iz zabranjene oblasti, a pola te promene radi agent *i*.

**Linearno programiranje** (`linear_program1/2/3`): tražimo brzinu najbližu željenoj koja je u preseku svih polu-ravni i unutar kruga maksimalne brzine.
- `linear_program2` dodaje polu-ravni jednu po jednu. Ako trenutno rešenje krši novu, novo rešenje je na granici te polu-ravni (`linear_program1` traži najbolju tačku na toj liniji). Ovo je inkrementalni algoritam, u proseku linearan po broju ograničenja.
- `linear_program3`: ako u gustoj gužvi presek ne postoji, bira brzinu koja **najmanje krši** ograničenja.

**Zidovi** (`orca_wall_line`): pojednostavljenje u odnosu na RVO2. Zid je duž, a ograničenje glasi "ne prilazi zidu brže nego što stigneš da staneš". Za prave zidove (hodnik) daje isto što i RVO2. RVO2 dodatno tačno obrađuje uglove poligona, što ovde nije potrebno.

## `crowd.*`: agenti i paralelni korak

**Podaci su u obliku "strukture nizova"**: `pos_`, `vel_`, `pref_`... su posebni vektori. Petlje tako čitaju memoriju redom, što je bitno za brzinu i skaliranje.

**Prostorno heširanje (`SpatialHash`)**: ravan se deli na ćelije veličine `neighbor_dist`. Svaki agent se smesti u "kantu" po heš vrednosti svoje ćelije (sortiranje prebrojavanjem, O(n)). Sused može biti samo u 3×3 okolnih ćelija, pa se pretražuje samo tu. Ukupno je to O(n) po koraku, umesto O(n²) kod grube sile (`brute_force: true`, za poređenje). RVO2 za isto koristi k-d stablo (O(n log n)), pa je zbog ovoga naš korak brži.

**`step()`**:
1. izgradi heš (sekvencijalno; paralelna izgradnja je moguće proširenje);
2. `#pragma omp parallel for schedule(dynamic, 64)`: za svakog agenta susedi → ORCA linije → LP → `new_vel_[i]`. Svaki agent čita samo **staro** stanje i piše samo svoj `new_vel_[i]`, pa nema zaključavanja, a rezultat je **bit-identičan** za bilo koji broj niti (test "parallel determinism"). `dynamic` se koristi jer agenti u gužvi imaju više suseda i duže se računaju;
3. paralelno pomeranje svih agenata.

`StepTiming` meri vreme svakog dela, pa se vidi koliki je sekvencijalni deo (Amdahlov zakon).

## `city.*`: grad, rute, turisti

- **`StreetGraph`**: čvorovi i deonice iz `data/processed/`. Susedstvo je u CSR formatu (kompaktni nizovi), a ulice su dvosmerne za pešake.
- **`Router`**: za svaki cilj (znamenitost ili izlaz) jedan Dijkstra **od cilja**. Rezultat je za svaki čvor "sledeći čvor ka cilju" (`next_node`). Agent tako ne nosi celu rutu, samo pita "gde sad?". Ciljevi su nezavisni, pa se računaju **paralelno** (`#pragma omp parallel for` po ciljevima).
- **Rutiranje:**
  - `shortest`: cena deonice je njena dužina;
  - `crowd_aware`: svakih 60 s cena = dužina / (brzina · Weidmann(gustina)) · (1 + `crowd_penalty` · gustina), pa gušće ulice postaju "duže" i rute ih zaobilaze. Prvi deo je stvarno usporenje, a drugi koliko gužva *smeta* (0 = samo vreme). Gustina deonice je broj agenata / (dužina · širina); meri se svakih 10 s i izglađuje kroz vreme.
- **Turisti biraju samo znamenitosti do `max_trip_km` (4 km)** od mesta odakle kreću, jer na mapi celog grada niko ne pešači od Zemuna do Slavije.
- **Agenti** (`Agent`):
  - **turisti** biraju 2–4 znamenitosti po popularnosti, obilaze ih redom najbližeg suseda i vraćaju se na mesto odakle su došli;
  - **lokalni prolaznici** idu od jednog ulaza do drugog.

  Stanja su `Walking` → `Visiting` (agent je u objektu, pa nije u gužvi; trajanje posete raste sa popunjenošću) → `Walking` → ... → `Done`.
- **Napredovanje po ruti:** čvor je dostignut ako je agent bliže od `arrive_radius` ili ga je već prošao (projekcija na deonicu). Tada uzima sledeći čvor iz rutera.
- **Metrike:** svakog minuta broj agenata po stanju, prosečna brzina, odnos brzine i željene brzine i najveća gustina (sa imenom ulice). Na kraju za svakog agenta:
  - **vreme izgubljeno zbog gužve** = vreme hodanja − pređeni put / željena brzina;
  - **obilazak** = pređeni put − najkraći put.

  Obilazak može biti i malo negativan, jer agenti "seku" krivine na čvorovima (unutar `arrive_radius`).

## `validation.*`: poređenje sa RVO2
`Engine` je zajednički interfejs, a imamo dve implementacije: `OwnEngine` (naš ORCA) i `Rvo2Engine` (omotač oko RVO2). Isti scenario se pušta kroz obe:
- **lockstep:** isti start, korak po korak, beleži se prvi korak u kom se pozicije razlikuju za više od 1 cm;
- **circle:** 250 agenata, 10 ponavljanja sa malim slučajnim pomerajem starta, poređenje proseka;
- **corridor:** dvosmerni hodnik sa periodičnom granicom, brzina u zavisnosti od gustine.

RVO2 se uključuje sam ako je instaliran u `~/rvo2` (ili `-DRVO_DIR=.../lib/cmake/RVO`).

## `main.cpp`: komande
- `run`: gradska simulacija, CSV-ovi u `results/outputs/<ime>/` i red u `results/eksperimenti.md`;
- `validate`: poređenje sa RVO2;
- `bench`: ms po koraku za broj agenata × broj niti × algoritam.

## `viewer/viewer.cpp`: prozor
raylib prozor koji pokreće isti kod simulacije kao `crowdless run` (prikaz ništa ne menja u simulaciji).

- **Mapa:** ulice se crtaju po klasi (glavne, sporedne, pešačke, staze) i po gustini: od boje ulice preko tirkizne (ima ljudi), žute (~0.5 /m²) i narandžaste (~1 /m², hod se primetno usporava, Weidmann) do crvene (≥ 1.6 /m²). Ulice sa gustinom iznad 0.2 /m² dobijaju i „sjaj“. Izbliza ulice imaju svoju stvarnu širinu.
- **Pešaci:** terakota su turisti, plavi lokalni; svaki ima kratak trag (gde je bio pre ~2 s), a izbliza se vidi i smer hoda. U tamnoj temi pešaci blago svetle, pa se gužve vide i iz daleka.
- **Znamenitosti:** veličina = popularnost, prsten = popunjenost (unutra / kapacitet), pulsiraju preko 80 %. Natpisi se ne preklapaju (pohlepno postavljanje po popularnosti).
- **Panel:** sat i napredak simulacije, broj turista/lokalnih/posetilaca, grafici broja ljudi na ulicama i najveće gustine kroz vreme, pet najgušćih ulica u tom trenutku, vreme koraka (ORCA).
- **Interakcija:** prelazak mišem daje podatke o ulici (gustina, brzina hoda u % slobodne), znamenitosti ili pešaku; klik na pešaka crta njegovu preostalu rutu (iz tabela rutiranja, `CitySim::router()`), `F` ga prati; mini-mapa prikazuje ceo grad i deo koji se vidi.
- **Teme (`T`):** „plan“ (podrazumevana) izgleda kao arhitektonski situacioni plan: papirna pozadina, bele zgrade sa senkom, zelenilo, voda, ružičasto popločanje pešačkih zona, drvoredi, nazivi ulica ispisani duž ulica (kurziv), natpisi znamenitosti verzalom, ruta izabranog pešaka kao crvena isprekidana linija, strelica severa i razmera 1 : N (za ekran od 96 dpi). Tu su i tamna i svetla tema.
- **Mapa (`basemap.*`):** poligoni iz `data/processed/areas.csv` dele se na trouglove (earcut, rupe = dvorišta), grupišu u pločice od 500 m i jednom šalju na grafičku karticu kao `Mesh`; svaka tema samo menja boju sloja. Senka zgrade je traka koju „prebriše“ svaki zid okrenut od sunca (sunce sa severozapada), dužine 1.2 m po spratu, crtana množenjem boja. Drveće: drvoredi duž glavnih i pešačkih ulica (svakih ~11 m, sa obe strane) i nasumično u parkovima i šumama (stalni seed). Bez `areas.csv` crtaju se samo ulice i drvoredi.
- **Ulice:** crtaju se širinom kolovoza po tipu (npr. primarna 13 m) sa trotoarima od 2.5 m; izbliza gustina boji trotoare i pešačke površine, a izdaleka celu ulicu.
- **Brzina na celom gradu:** pozicije čvorova i okviri deonica računaju se jednom; deonica pod mišem traži se u uniformnoj mreži ćelija (60 m), pa ceo grad (200 000+ deonica) ostaje tečan.

`--screenshot slika.png --at 3600` napravi snimak posle sat vremena simulacije (`--focus`, `--follow`, `--light` važe i tu).

## Šta je pretpostavka (za poglavlje "Ograničenja")
Širine ulica po tipu, brzine hoda, broj turista i lokalnih u minuti, trajanje posete i kapaciteti, ulazne tačke. Sve se menja u `configs/*.yaml` i `src/prepare_data.py`, bez prevođenja.
