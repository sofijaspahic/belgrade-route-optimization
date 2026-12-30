# Task 1 | Stratifikovani Monte Karlo u FineTech-u

Istorijski presek pre integrisane kampanje. Za konačno poređenje metoda videti [Task 4](TASK4_IZVESTAJ.md).

**27.12.2026.** Lokalna grana `milica/integracija`, osnova `adc458d`. Izmene nisu poslate na GitHub. Završna kampanja nije pokrenuta.

## Prethodno stanje i odluke

Pregledani su generator, simulator, OpenMP runner, matrice, statistika, oba kriterijuma optimizacije, raniji eksperimenti i skripte. U grani nije postojala verzija `docs/ISTRAZIVANJE.md`. Stariji lokalni dokument i CSV rezultati pregledani su kao istorijski materijal i ostavljeni u izvornim folderima.

- `variance_reduction.cpp` obrađuje skalarnu funkciju i već procenjuje grešku iz proseka parova. `paired_mc.cpp` i `paired_experiment.hpp` koriste devet koordinata, biraju kratku turu iz odeljka study, isključuju skupljanje kašnjenja za matrice i prekidaju eksperiment na nepotpunoj turi. U starim CSV rezultatima kašnjenje je udeo turista, a sredina i CVaR odnose se na proseke scenarija. Vreme je bilo dostupno samo za najveći N.
- `monte_carlo.cpp` već povezuje `make_inputs`, `make_config`, `bg::run_belgrade`, posmatrana kašnjenja, upis matrice i ponovno čitanje. Uključeno je opciono kopiranje zapisa turista. Novi eksperiment za sve metode plaća isti trošak matrica. Ranija vremena iz paired_mc nisu uporediva sa novim vremenima.
- `parallel_runner.cpp` već drži unutrašnje petlje na jednoj niti i koristi dinamičku raspodelu. Novi program izvršava blokove novih scenarija preko `run_tasks` i `run_scenario`. Tako prethodno napisane matrice ostaju dostupne. Pozivanje `run_monte_carlo` za svaki blok obrisalo bi matrice ranijih blokova iz istog direktorijuma.
- `summarize_risk` je već podržavao relativne težine i matematički ekvivalentnu formulu CVaR preko viška iznad VaR. Uvedena je direktna integracija gornjih 5% mase i posebna veličina za prekoračenje roka. `evaluate_route` je već primao težine. Adapter za pretragu ih ranije nije prosleđivao.
- Isti redosled matrica i težina koristi se za sve algoritme. Svaka deonica date ture čita se iz iste matrice pre računanja rizika. Proverava se podudarnost cilja sa `evaluate_route` za svaki dostupan rezultat. Formule E[T]+λ·SD i E[T]+λ·CVaR95 ostaju iste. Algoritmi u `tsp.cpp`, transformacije devet ulaza, model simulatora i OpenMP raspored ostali su nepromenjeni.

[Metodologija, formule, seedovi, šema CSV fajlova i tačne komande](ISTRAZIVANJE.md) pokrivaju reprodukciju sva tri dizajna.

## Pregled fajlova

| Fajlovi | Promena |
|---|---|
| src/hpc/stratified.hpp, src/hpc/stratified.cpp | Novi plan uzorka, dodela stratuma, generisanje blokova, SE po dizajnu i evidencija nezavršenih tura |
| src/hpc/compare_mc.cpp | Novi program za tri metode, čitanje dizajna, zasebna vremena, optimizator, izveštaji i poređenje replikacija |
| src/hpc/scenario_generator.hpp, src/hpc/scenario_generator.cpp | Opcioni offset u plain_scenarios za nastavak bez ponavljanja ID-eva, uz zaštitu od prekoračenja opsega |
| src/hpc/monte_carlo.hpp, src/hpc/monte_carlo.cpp | Opcija keep_tourists i zapisi turista po scenariju. Raniji pozivi ostaju bez dodatnog kopiranja zapisa |
| src/hpc/optimizer.hpp, src/hpc/optimizer.cpp | Opcione težine uz isti redosled scenarija. Sa praznim težinama ostaje raniji interfejs i brzi SD obračun |
| src/hpc/risk_metrics.hpp, src/hpc/risk_metrics.cpp | Očekivano prekoračenje i CVaR sa delimičnom graničnom masom |
| CMakeLists.txt | Novi izvršni program, izvorni modul, test statistike i test niti |
| tests/test_stratified.cpp, tests/stratified_threads.cmake | Novi testovi A–H na poznatim vrednostima i maloj mreži |
| configs/hpc/stratified_smoke.yaml, stratified_small.yaml, stratified_final.yaml | Novi dizajni sa istim parametrima rute i simulatora |
| POKRENI_STRATIFIKACIJU.ps1, 8_STRATIFIKACIJA.bat | Novo pokretanje sa zasebnim izlaznim folderima. BAT pokreće samo najmanji ogled |
| docs/ISTRAZIVANJE.md, docs/TASK1_IZVESTAJ.md | Nova metodologija i izveštaj na ovoj grani |
| docs/INTEGRACIJA.md, docs/dnevnik.md, results/eksperimenti.md | Uputstvo za integraciju i evidencija završenih provera |

## Build i testovi

Release, Ninja, GCC 15.2 i OpenMP na Windowsu. CMake konfiguracija i build su uspeli. Završni CTest je prošao 17/17 grupa za 14,76 s. Postojeće grupe all, intersection_mixed, intersection_turns, intersection_vulnerable, intersection_signals, intersection_completion, intersection_real_map_data, belgrade_full_map_data, belgrade_smoke, advanced_mc, route_optimizer, reference, study, monte_carlo i integrated_route prolaze zajedno sa stratified_statistics i stratified_threads.

| Provera | Ishod |
|---|---|
| A | Alokacija za 280 iznosi 70/140/70. Prošli su neparni N, male veličine, minimum za procenu varijanse i odbijanje nevalidnih granica i verovatnoća |
| B–C | Svi ispitani latentni uzorci su u svom intervalu. Ostalih osam koordinata identično je onima iz plain_scenarios pri istim seedovima. Proverene su pojedinačne težine, zbir po stratumu, ukupna masa i prefiksi |
| D | Sredine 15, 35 i 55. Unutrašnje varijanse 50. Ukupna sredina 35, empirijska varijansa trajanja 225, procenjena varijansa sredine 9,375 i SE ≈ 3,06186 |
| E | Za rok 25 i težine 0,50/0,30/0,17/0,03 dobijeni su sredina 19,1, P = 0,20, prekoračenje 3,1, VaR95 = 30 i CVaR95 = 72. U rep ulaze 0,03 mase na 100 i 0,02 na 30 |
| F | Analitički ogled ispod prolazi unapred zadate tolerancije |
| G | Sintetička mreža, dva prefiksa 6 i 10, dve replikacije, 60 poziva po broju niti. Iste matrice, zapisi, težine, seedovi i procene na 1 i 2 niti. Vreme i broj niti isključeni iz poređenja |
| H | Provereni su obični uzorci, dopune antitetičkih parova, SE parskih proseka, stari neponderisani format i promena optimalnog redosleda sa nejednakim težinama za oba kriterijuma |

**Kontrolisana funkcija X = U².** N = 20, 1200 replikacija po metodi. Ulazni seedovi 81000–82199 i 91000–92199. Teorijska sredina je 1/3. Za interval [a,b] sirovi moment reda k je (b^(2k+1) − a^(2k+1))/((2k+1)(b−a)). Test koristi teorijske momente do četvrtog reda i granicu od pet standardnih grešaka za sredinu i empirijsku varijansu. Za prosek procenjenih varijansi koristi pet empirijskih standardnih grešaka.

| Metoda | Prosečna procena | Varijansa između replikacija | Teorijska varijansa | Prosek procenjene varijanse unutar replikacije |
|---|---:|---:|---:|---:|
| Plain | 0,331843 | 0,00421788 | 0,00444444 | 0,00440598 |
| Stratified | 0,332422 | 0,000786657 | 0,000733507 | 0,000725230 |

Manja varijansa je potvrđena na kontrolisanoj funkciji. Rezultat se ne prenosi automatski na turističku rutu.

## Provere na beogradskoj mreži

**Kratka proba.** Master 2711, 8 scenarija po metodi, jedna replikacija. Između 1 i 4 niti podudaraju se 24 matrice po sadržaju, 24 scenarijska i 144 individualna zapisa, tri reda statistika, tri stratuma i 12 ocena redosleda, kada se izostave trajanja izvršavanja i broj niti. Nijedna tura nije ostala nezavršena. Ispod su vremena završne provere na 4 niti. Ponovljeni isti seedovi ne predstavljaju nezavisne replikacije.

| Metoda | Sredina (s) | SE (s) | Kašnjenje proseka | Kašnjenje turiste | VaR95 i CVaR95 (s) | Vreme računanja (s) |
|---|---:|---:|---:|---:|---:|---:|
| Plain | 3081,19 | 37,67 | 75% | 62,50% | 3256,93 | 1,52 |
| Antithetic | 3077,14 | 31,37 | 75% | 64,58% | 3314,86 | 1,68 |
| Stratified | 3084,88 | 52,00 | 75% | 58,33% | 3285,05 | 1,65 |

**Mali ogled.** Master 2712, 4 niti, dve replikacije po metodi, N = 20 kao prefiks i N = 28 ukupno. Svih 168 poziva je završeno bez nepotpunih scenarija, uz šest tokova ulaza i 168 različitih internih seedova. Nezavisno su iz CSV fajlova provereni sredina, masa, kašnjenje, prekoračenje i CVaR preko viška iznad VaR za 12 redova procena, kao i empirijska varijansa, VRF, VR% i RE za 60 redova poređenja gde su definišeni.

| Metoda pri 28 | Varijansa procene sredine (s²) | Prosečno vreme (s) | RE sredine | RE kašnjenja scenarija | RE CVaR95 |
|---|---:|---:|---:|---:|---:|
| Plain | 739,81 | 5,63 | 1 | 1 | 1 |
| Antithetic | 1024,81 | 5,29 | 0,768 | 1,064 | 0,093 |
| Stratified | 314,92 | 5,92 | 2,234 | 0,238 | 0,201 |

Dve replikacije daju samo jedan stepen slobode za empirijsku varijansu. Pri N = 28 u rep ulazi masa 1,4 ishoda. Brojevi proveravaju tok računanja, a nisu pouzdan rang metoda. Niže vreme pri jednom pokretanju nije dokaz ubrzanja.

**Regresija.** Ponovljen je postojeći `paired_mc` sa `configs/hpc/parovi_proba.yaml` i novim izlaznim folderom. Svih 80 sirovih zapisa poklapa se sa starom lokalnom probom. Promena načina sabiranja repa dovela je do razlike manje od 10⁻⁹ s u jednoj proceni CVaR95. Prethodni rezultati nisu prepisani.

## Ograničenja i naredni zadatak

- U ovom ogledu mere se putovanje i čekanje bez zadržavanja na lokacijama. Procena iz matrica i opaženo vreme pojedinačne simulacije imaju različito značenje.
- Program čuva matrice za svaki scenario. Pre velike kampanje proveriti slobodan prostor i proceniti cenu upisa. Računski budžet se za sada poredi preko RE i zabeleženih vremena.
- Nije sprovedena validacija rangiranja metoda na više ruta ili nezavisnom velikom referentnom skupu. Nema procene RMSE. Za zaključke o repu treba povećati broj nezavisnih replikacija i broj scenarija.
- Sledeći zaseban zadatak je adaptivno određivanje budžeta za sredinu. Unapred zadati ciljnu poluširinu intervala u sekundama, nezavisan pilot, minimalan i maksimalan N i proveru pokrivenosti na nezavisnim replikacijama. Trošak pilota uračunati u ukupno vreme. Za parove koristiti broj parova, za stratume njihove doprinose varijansi. Pravilo za sredinu ne garantuje preciznost VaR ili CVaR. Adaptivno uzorkovanje u ovoj verziji nije uključeno.
