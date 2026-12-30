# Dnevnik rada

Posle svakog radnog termina: urađeno, problemi, sledeće.

## 2026-11-26

**Urađeno**
- Postavljen repozitorijum po šablonu predmeta (CLAUDE.md, configs/, data/, results/, docs/).
- Sopstvena implementacija ORCA (orca.cpp): polu-ravni, linearno programiranje LP1/LP2/LP3, zidovi.
- Paralelni korak simulacije (OpenMP) i prostorno heširanje za pretragu suseda.
- Validacija prema RVO2: iste putanje za 2 i 12 agenata; statistički slični rezultati za 250 agenata u krugu; ista kriva brzina-gustina u hodniku do ~1 pešaka/m².
- Gradska simulacija: mreža ulica, rutiranje (Dijkstra, paralelno po ciljevima), turisti i lokalni prolaznici, posete znamenitostima, metrike.
- Prozor uživo (raylib), testovi (19 provera), grafici.

**Problemi**
- Preuzimanje OSM podataka nije moguće iz svakog okruženja; dodata testna mreža.
- Simetričan scenario kruga je haotičan, pa se putanje dva algoritma razilaze posle susreta u centru: poređenje je zato statističko.

**Sledeće**
- Preuzeti prave ulice (data/README.md) i pokrenuti baseline i crowd_aware.
- Benchmark na računaru sa više jezgara (1–8 niti).

## 2026-11-27

**Urađeno**
- Preuzet OSM za ceo Beograd (Geofabrik + osmium, jer su Overpass serveri bili preopterećeni); `prepare_data.py` čita GeoJSON, koristi latinična imena ulica (`name:sr-Latn`).
- Mreža: 210 593 čvora, 235 350 deonica. Simulator prilagođen veličini grada (gustine se mere na 10 s, `float` tabele rutiranja, prozor crta samo vidljivi deo).
- Turisti biraju znamenitosti do 4 km; nove znamenitosti i ulazne tačke (Zemun, Novi Beograd, Ada, Muzej Jugoslavije...).
- Kašnjenje razdvojeno na vreme izgubljeno u gužvi i obilazak; dodat `crowd_penalty` za rutiranje.
- Tema „plan“ (izgled situacionog plana): zgrade, parkovi, šume i voda iz OSM-a (`prepare_data.py areas`), senke zgrada po broju spratova, drvoredi, nazivi ulica duž ulica, sever i razmera.
- Novi izgled prozora uživo: tamna i svetla tema, font sa našim slovima, sjaj gužve na ulicama, tragovi pešaka, prstenovi popunjenosti znamenitosti, grafici u panelu, mini-mapa, klik na pešaka prikazuje njegovu rutu.

**Problemi**
- Overpass: 406 bez User-Agent-a, zatim preopterećenje (502). Rešeno preko Geofabrik-a.
- Pri realnom broju turista gustine su niske, pa `crowd_aware` bez kazne za gužvu ne menja rute.

**Sledeće**
- Kalibrisati broj turista i lokalnih (podaci o posećenosti?), ponoviti eksperimente sa više seed-ova.
- Kriva kompromisa: `crowd_penalty` 0, 2, 5, 10, 20 → vreme u gužvi naspram obilaska.
- Benchmark na računaru sa više jezgara.
# 2026-11-30 — multimodalna osnova za turističko rutiranje

- Auditirana su gradska, ORCA/turistička i lokalna raskrsnička jezgra.
- Dodat je javni modalni routing API sa jednosmernošću i zatvaranjima.
- Dodat je eksplicitni kontroler transfera kroz gradski čvor.
- Dodat je full-city turistički itinerary i centralni demonstracioni scenario.
- Dodat je CSV metrika po vezi i vizuelni prikaz turista, POI, semafora i redova.
- Dodati su deterministički testovi male mreže i reproduktivnosti.
- Poznato ograničenje: lokalna geometrija Palate nauke nije automatski preneta
  na sve gradske raskrsnice; kalibracija realnim protocima nije urađena.

# 2026-11-30 — konfigurabilna populacija

- Dodati su `initial` i `dynamic` režimi populacije sa stopama po modu.
- Broj, seed, trajanje, korak, potražnja, brzine, spawn/odredišta i semafori
  učitavaju se iz YAML-a bez recompilation-a.
- Dodati su small/medium/large preseti (100/1.000/5.000 maksimalnih agenata).
- `population_metrics.csv` odvaja configured/generated/active/waiting/completed/removed.
- Vizuelizacija prikazuje aktivne i generisane/završene brojeve i čita dt i
  signalni plan iz istog YAML-a.
- Nije dodata nova HPC paralelizacija.

# 2026-12-01 — grafički panel za konfiguraciju

- Dodat je Windows/Tkinter panel `PODESI_I_POKRENI.bat`, bez novih Python
  biblioteka.
- Panel menja populaciju, dolaske, simulacione parametre, brzine, mrežu,
  semafore, broj niti i način pokretanja, pa čuva zaseban custom YAML.
- Generički launcher podržava `-SkipBuild`, `-Threads` i headless pokretanje.
- Ispravljen je čitač preset YAML-a za mapiranja koja imaju komentar iza
  dvotačke; ukupni brojevi i stope dolazaka sada ostaju odvojeni.

# 2026-12-01 — turistički itinerari i vremenske metrike

- Dodat je izbor starta, više atrakcija, opcionog kraja, walking/cycling moda
  i shortest-distance/shortest-time/congestion-aware preferencije.
- Dodati su per-agent turistički statusi, posete, vremena i razlozi nepotpunog
  itinerara; centralni scenario završava 20/20 turista.
- Dodati su modalno odvojeni vremenski snimci gužve po vezi.
- Ograničena integracija dva uzastopna raskrsnična čvora proverena je za auto,
  bicikl i pešaka, bez dvostrukog vlasništva nad agentom.
- Pojačan je LOD Python prikaza; prvi frame pune mape smanjen je sa 2,37 na
  1,58 s, dok učitavanje mape ostaje glavno ograničenje.
- Nije uvedena nova HPC paralelizacija niti optimizacija redosleda atrakcija.

# 2026-12-02 — Windows duge putanje

- CMake build je premešten u kratki, deterministički hash direktorijum pod
  `%USERPROFILE%\AppData\Local\SmartBelgradeBuild`.
- Gotov program se kopira u `bin\crowdless.exe`, koji koriste svi launcheri.
- Rešenje je provereno čistim MSVC build-om i sa 9/9 CTest ciljeva.

# 2026-12-02 — regionalni prikaz mape

- Vizualizacija sada čita `center_lat`, `center_lon` i `center_radius_m` iz
  scenarija i ne zadržava udaljene segmente van regiona.
- Za radius 3000 m broj segmenata pada sa 707.761 na 55.541, prvi frame na
  0,55 s, a peak memorija na približno 183 MB.


# 2026-12-02 — ispravke rutiranja sa gužvom

- `congestion_snapshots.csv`: kolone `estimated_*_s` su ranije bile konstante
  slobodnog protoka, a čekanja kumulativna. Sada sadrže izmereno kašnjenje po
  intervalu i modu (`*_traversals`, `*_delay_s`).
- Učitavanje gužve (`load_congestion_delays`) više ne meša modove i ne
  prepisuje vrednosti poslednjim intervalom; agregira ponderisano brojem
  prolazaka, uz opcioni vremenski prozor.
- Vreme posete znamenitosti se više ne upisuje kao vreme prolaska sledeće veze.
- `run_belgrade(network, config)`: mreža se učitava jednom i deli.
- `--headless`: bez `trajectories.csv` (centralni scenario 2,7 s → 1,5 s simulacije).
- Novi testovi (81 provera); svih 9 CTest ciljeva prolazi; rezultati isti za 1 i 2 niti.
# 2026-12-03 — završna stabilizacija

- Ograničen je numerički korak na 0,05–0,50 s; ekstremna vrednost 20 s se odbija.
- Congestion loader proverava vremenski redosled i prozor, a negativan šum kašnjenja svodi na nulu.
- Panel je dobio headless režim, vremenski prozor gužve i zaštitu od prepisivanja rezultata.
- Vizualizacija odvojeno prikazuje sve aktivne i trenutno vidljive agente.
- Čist MSVC build: 9/9 CTest grupa i 85/85 C++ provera.

# 2026-12-09 — Procena rizika i antitetičko uzorkovanje

- Proverene su sredina, kovarijansa, prekoračenje roka, VaR, CVaR i funkcija cilja na testnim matricama.
- Običan Monte Karlo i antitetički parovi upoređeni su na funkciji sa poznatim očekivanjem. Prošlo je svih 10 CTest testova.
- Sledeći korak je stratifikacija i dogovor o ulazu za povezivanje sa generatorom scenarija.

# 2026-12-26 — Generator scenarija i osnovni Monte Karlo

- Urađeno: generator scenarija iz vektora uniformnih brojeva, sekvencijalni i OpenMP runner, statistika sa konvergencijom, program `run_monte_carlo`, testovi i grafikoni. Opis je u [MONTE_CARLO.md](MONTE_CARLO.md).
- Provera: prolazi svih 12 CTest grupa. Matrice su iste na 1, 2, 4 i 8 niti. Jedan scenario daje isti `congestion_snapshots.csv` kao komanda `crowdless belgrade`.
- Problemi: oko 99,8% varijanse vremena dolazi od pretpostavljene brzine hoda, a ne od gužve. Merenje ubrzanja je sa mašine sa 2 procesora.
- Sledeće: potvrditi interfejs sa Milicom i Sofijom, pokrenuti `2_MERENJE_UBRZANJA.bat` na računaru sa više jezgara i odlučiti da li se potražnja povećava.

## 2026-12-27 — Integracija tri modula

- Spojeni su simulator sa matricama i zapisom putanje, generator scenarija, optimizator i procena rizika. Glavni program i samostalni optimizator koriste isti izbor SD ili CVaR95.
- Ispravljena je granica VaR95. Za niz 1–280 dobijamo 266 i CVaR95 od 273,5. Testovi obuhvataju ponderisane podatke, promenu redosleda, nezavršene ture i poređenje solvera.
- Release je prošao 15/15 testova sa mapama i 12/12 dostupnih u čistoj kopiji bez mapa. Tri testa mapa u drugoj kopiji označena su kao isključena.
- Slede stratifikacija, nezavisna ponavljanja i validacija više vrednosti λ na zajedničkom test skupu.

## 2026-12-27 — Stratifikacija po potražnji

- Uvedena je uporedna proba tri načina uzorkovanja na istoj ruti. Ista lista matrica i težina ide u pretragu i evaluaciju. Očuvani su prethodni eksperimenti.
- Prošlo je 17/17 testova. Poklopile su se probe na 1 i 4 niti. Proveren je i obračun na malom uzorku sa dve replikacije. [Izveštaj](TASK1_IZVESTAJ.md).
- Pre velikih merenja treba planirati vreme i prostor za matrice. Predlog zasebnog zadatka je izbor budžeta prema ciljnoj grešci sredine.

## 2026-12-27 — Adaptivni Monte Karlo

- Uveden je nezavisan pilot za izbor glavnog N kod sve tri metode. Dodati su kontrola ukupnog budžeta, poređenje sa fiksnim uzorcima, evidencija repa i provere nezavršenosti.
- Prošlo je 19/19 testova. Ispravljena je računica u primeru C. Za N = 80 varijansa iznosi 5,625 s². Najmanji N je 71.
- Kratka i mala proba obuhvatile su 441 poziv. U maloj probi ostvarena je ušteda poziva uz samo 2/6 pogodaka adaptivno i 6/6 fiksno. [Izveštaj](TASK2_IZVESTAJ.md).
- Slede profilisanje i procena potrebnog broja ponavljanja. Završni ogled čeka odobrenje.

## 2026-12-27 — Profilisanje i skaliranje

- Sačuvana polazna verzija 241a3d7. Izmereni su mreža, pojedinačne faze scenarija, raspodela po nitima, statistika i optimizacija. Dodate su tri politike raspodele, tri I/O režima, izvoz metrika i grafikoni.
- Smanjene su privremene alokacije i kopiranje pri pretrazi puteva. Blok sa osam niti skraćen je za 25,2% samo memorijskim izmenama i za 27,0% kombinovanim izmenama. Kombinovana ušteda za ceo ogled je 7,4%. Rezultati zavise od učitavanja mreže.
- Prošlo je 20/20 testova. Dodatno su se poklopile 332 izvezene matrice sa originalom. [Izveštaj](TASK3_IZVESTAJ.md) i [tabela](../results/figures/task3/summary.csv).
- Za 28 scenarija najbolje ukupno vreme je na 16 niti, a najbolje vreme bloka na 22. Ponoviti ova merenja pre izbora finalnog p. Velika kampanja nije pokrenuta.

## 27.12.2026. — Task 4, kratka integrisana provera

- Pregledani su prethodni eksperimenti i napravljen je [plan](TASK4_PLAN.md). Pre i posle dopuna prošlo je 20/20 testova. Dodati su automatizacija, provere, nezavisna validacija ruta i nastavak iz sačuvanih koraka.
- Posle treninga prekinuta je priprema YAML-a zbog dva različita ključa attractions. Ispravljena je zamena u sekciji turističke ture i nastavljen je isti ogled. Završeno 21/21 koraka sa 483 poziva i bez nezavršenih tura. Ponovna analiza koristi sve postojeće rezultate.
- [Izveštaj](TASK4_SMOKE.md) razdvaja efekte implementacije, uzorkovanja i izbora rute. Sledeća je minimalna kampanja po odobrenju.

## 27.12.2026. — Task 4, završna evaluacija

- Minimalna kampanja je prošla 65 koraka sa 7.185 poziva. Prvi standardni pokušaj stao je na A_112_1_1. Novu standardnu seriju od 17:03 do 18:21 analizirali smo zasebno.
- Standard je prošao 108 koraka sa 40.705 poziva. Ponovna analiza iz sačuvanih izlaza dala je jednake tabele. Prošlo je 20/20 CTest testova. [Izveštaj](TASK4_IZVESTAJ.md) i [grafikoni](../results/figures/task4/plots/) uključuju i promašaje ciljne preciznosti.
- Extended ostaje opcija. Za pouzdaniju procenu uspešnosti adaptacije bilo bi korisnije povećati broj replikacija za isti cilj i pilot.

## 27.12.2026. — Task 5, provera pred predaju

- Izdvojena je lokalna grana integration/final-release od a99c17d. Proverena je puna istorija i poreklo timskih modula. Individualne grane i main ostaju netaknuti.
- Čist Release build i svih 20 CTest testova prošli su sa lokalnim podacima. Potvrđeni su isti rezultati na 1 i 4 niti, saglasnost optimizatora i reprodukcija zbirnih tabela Taska 4 iz postojećih zapisa.
- U tri fiksna redosleda na 20 novih scenarija po redosledu završeno je svih 360 obilazaka. Sredina izabrane ture kraća je za 38,35%. [Protokol i rezultati](TASK5_IZVESTAJ.md).
- Ispravljene su putanje pokretača i zastarela objašnjenja. Nova grana nina-monte-carlo pokazuje na već integrisani fcff471. Predlog PR-a čeka pregled.

## 28.12.2026. · Extended

Pokretanje od 00:11:57 do 02:08:03 završeno je sa 134 koraka i 69.668 poziva. Nije bilo nezavršenih tura. Kampanja produžava već postojeće tokove. Prvih deset replikacija i matrice ne računamo ponovo kao nezavisne rezultate. Sledeće je bilo poređenje sa standardnom fazom i priprema prikaza.

## 28.12.2026. · Provera izdanja i demonstracije

Iz lokalnih izlaza ponovljena je analiza, uključujući uparene podatke 360 obilazaka. Sačuvani su i nepovoljni rezultati. U poseban izveštaj objedinjeni su završni nalazi, a prethodni izveštaj o simulatoru ostao je prilog.

Iz dostavljene arhive preuzeti su odabrani delovi postojećeg prikaza. Izvorni dashboard prikazivao je minimal. Nova verzija eksplicitno učitava extended i standard. U testu pokretanja obilaska uočen je kratak razmak od polaska do prvog zapisa. Prikaz sada čeka prvi raspoloživ položaj. Smanjen je i višak visine prikaza adaptacije. Lokalni paket je ponovo proveren bez mreže.

Čist Release build, 20 CTest slučajeva, 227 dodatnih provera i integraciona proba prošli su na pripremljenoj grani. Provereni su Git vrhovi i pripremljen lokalni predlog PR-a. Sledeće je proba izlaganja na prezentacionom računaru. Objavljivanje i spajanje čekaju odluku tima.

## 28.12.2026. · Interaktivni rezultati u opisu projekta

Objavljena je [verzija sa agregatima](https://tadicmilica400-jpg.github.io/finetech/) bez geografskih ulaza i snimaka. Klik na naslov ili sliku u README-u otvara sajt. Zadržan je zasebni lokalni prikaz sa mapom. Proverene su obe varijante u Chrome-u, uključujući promenu kampanje, prikaze ruta i prezentaciju. Na širini 390 px ispravljeno je prelamanje kontrola. Nije bilo novih simulacija. Za izlaganje sa snimcima ostaje predviđen lokalni paket.

## 28.12.2026. · Demo na GitHub Pages

Linkovi u opisu projekta, uputstvu za demo i prezentaciji sada vode na isti prikaz rezultata na GitHub Pages. Javni prikaz sadrži zbirne rezultate bez mape i snimaka. Za probu izlaganja ostaje da proverimo trajanje govora i prelaze između izlagačica.
