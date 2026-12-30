# Izveštaj: CrowdLess Belgrade

Istorijski zapis razvoja i validacije osnovnog simulatora. Navedeni brojevi testova odnose se na tadašnju verziju. [Zajednički izveštaj FineTech](izvestaj.md) sadrži završnu metodologiju i rezultate.

## 1. Uvod i istraživačka pitanja

## 2. Model
### 2.1 Kretanje pešaka: ORCA
### 2.2 Mreža ulica i rutiranje
### 2.3 Turisti, lokalni prolaznici i posete

## 3. Implementacija i paralelizacija
### 3.1 Prostorno heširanje
### 3.2 OpenMP: paralelni korak i paralelni Dijkstra

## 4. Validacija prema RVO2

## 5. Performanse (HPC)

## 6. Eksperimenti: shortest vs. crowd_aware

## 7. Ograničenja i dalji rad

## 8. Stabilizacija turističkog itinerara (2026-12-01)

Uveden je konfigurabilni start–atrakcije–kraj model za walking i cycling.
Rutiranje podržava najkraću dužinu, slobodno vreme i vreme iz prethodnog
snimka gužve. Centralni deterministički scenario završio je 20/20 turističkih
itinerara kroz Republic Square, Skadarliju i Tašmajdan. Duži scenario sa tri
turista za 3600 s završio je jedan itinerar, dok su druga dva tačno označena
kao delimična na kraju simulacije; nije korišćeno veštačko skraćivanje.

Vremenski snimci po vezi odvajaju automobile, bicikle i pešake. Testovi sada
pokrivaju višetačkasti završetak, delimičan napredak, nedostupnu atrakciju,
walking/cycling, opažene congestion troškove, zatvaranja i dva uzastopna
kontrolisana čvora. Prolazi 85 C++ provera i svih devet CTest ciljeva.

Profil pune Python mape pre jačeg LOD-a: učitavanje mape 15,18 s, prvi frame
2,37 s i peak 474,9 MB. Posle LOD izmene prvi frame je 1,58 s (oko 33% manje),
peak 445,6 MB; učitavanje svih segmenata ostaje oko 15,3 s i glavno je preostalo
vizuelno ograničenje.

## 9. Završna stabilizacija (2026-12-03)

Congestion-aware rutiranje koristi odvojena opažanja po modu i opcionom
vremenskom prozoru. Loader odbija obrnut prozor i neuređene vremenske oznake;
malo negativno sirovo kašnjenje, moguće kada je agent brži od nominalne
free-flow brzine, svodi se na nulu i nikad ne pojeftinjuje vezu. Debug log za
svaku turističku etapu navodi cilj, broj veza, dužinu, free-flow i procenjeno
vreme, kao i broj veza sa merenjem.

Numerički korak je ograničen na 0,05–0,50 s. Panel podržava headless režim,
vremenski prozor gužve i potvrdu pre prepisivanja rezultata. Vizualizacija
razdvaja aktivne agente u celoj simulaciji od onih vidljivih u kadru. Čist
MSVC build prolazi 9/9 CTest grupa i 85/85 pojedinačnih provera.

## Literatura
- J. van den Berg, S. J. Guy, M. Lin, D. Manocha. Reciprocal n-Body Collision Avoidance. Robotics Research (ISRR 2009), Springer, 2011.
- J. van den Berg, M. Lin, D. Manocha. Reciprocal Velocity Obstacles for Real-Time Multi-Agent Navigation. ICRA 2008.
- U. Weidmann. Transporttechnik der Fussgänger. ETH Zürich, 1993.
