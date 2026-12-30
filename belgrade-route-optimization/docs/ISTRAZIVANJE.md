# FineTech | Simulacija i optimizacija turističkih ruta pod neizvesnošću

> Tehnički prilog iz prethodne faze. [Završni izveštaj](izvestaj.md) koristi extended za HPC i uzorkovanje, a direktnu proveru ruta obrađuje zasebno.

## Motivacija i istraživačka pitanja

Turista obilazi unapred izabrane lokacije. Gužva, brzina hoda i vreme provedeno kod znamenitosti menjaju trenutak ulaska na sledeću deonicu. Redosled koji je brz u jednom scenariju može biti loš kada je potražnja veća. Procena odluke zahteva mnogo scenarija, a simulacija je znatno skuplja od pretrage nekoliko permutacija.

1. Kako skratiti vreme izvršavanja velikog broja nezavisnih simulacija?
2. Kako povećati preciznost procene za isti računarski budžet?
3. Kako efikasno izabrati turističku rutu u uslovima neizvesnosti i proveriti je na novim scenarijima?

Nina povezuje simulacioni model sa generatorom scenarija, osnovnim Monte Karlom i sekvencijalnim i OpenMP izvršavanjem. Milica određuje kako se uzorci formiraju i ponderišu, kako se procenjuju rizik i trošak i kako se moduli izvršavaju zajedno. Sofija koristi dobijene matrice za izbor i poređenje redosleda. Tim deli model grada, skup lokacija i formate. Jedan skup matrica omogućava ocenjivanje više redosleda bez ponavljanja skupog simuliranja za svakog kandidata. Odabrane rute zatim mogu da se provere direktno.

[Metodologija i merenja standardne kampanje](TASK4_IZVESTAJ.md) · [Dodatna provera simulatorom](TASK5_IZVESTAJ.md) · [Komande i preduslovi](../README.md)

## Model, vreme i odluka

Posmatramo usmerenu mrežu Beograda iz OpenStreetMap-a. Automobili, biciklisti i pešaci dolaze prema sintetičkim stopama. Model koristi vremenski korak 0,5 s, putanje kroz mrežu, semafore i ograničenja kretanja. Broj turista je šest po scenariju. Stope su u dolascima po minutu, brzine u m/s. Trajanje u sekundama je vreme od polaska do dolaska umanjeno za ostvarene posete. Čekanje ostaje uključeno. [Model grada](ARHITEKTURA_BEOGRAD.md) opisuje razliku između deonica i detaljne mikrosimulacije.

Neka je R = (a, π₁, …, πₖ, b), gde je π permutacija zadatih međustanica. Dᵢ(u,v) je procenjeno vreme usmerene deonice u scenariju i. Za svaku permutaciju prvo računamo Tᵢ(R) = Σⱼ Dᵢ(Rⱼ,Rⱼ₊₁). Sve deonice su iz iste matrice, čime zadržavamo zavisnost njihovih kašnjenja. Neprohodna deonica isključuje kandidata. Tražimo minimum jednog od dva kriterijuma za λ ≥ 0.

| Kriterijum | Funkcija cilja u sekundama | Značenje |
|---|---|---|
| sd | J(R) = E[T] + λ SD(T) | Kažnjava rasipanje oko sredine |
| cvar95 | J(R) = E[T] + λ CVaR₉₅(T) | Daje dodatnu težinu najdužim vremenima |

Za λ = 0 oba kriterijuma svode se na sredinu. Porede se kandidati za isti kriterijum i λ. Za SD se koristi koren opisne varijanse nad raspodelom scenarija. Potpuna pretraga ocenjuje svih k! permutacija za male k. Najbliži sused dodaje stanicu s najmanjim troškom produženog prefiksa. 2-opt kreće od te ture i prihvata poboljšanja obrtanjem segmenata uz ponovno ocenjivanje usmerenih deonica. Broj evaluacija uključuje inicijalizaciju. [Opis algoritama](OPTIMIZACIJA.md)

Važno je razlikovati procenu Tᵢ iz matrice i direktno vreme grupe Xᵢ(R). Matrica uvažava posmatrana kašnjenja i koristi brzinu scenarija. Turisti u simulatoru prate putanje prema zadatoj preferenciji najkraćeg rastojanja, sa pojedinačnim brzinama i dolascima. U Tasku 4 D–G procenjuju **fiksnu** kratku turu. H–J biraju i proveravaju redoslede na matricama. Task 5 ponavlja tri zamrznuta redosleda direktno u simulatoru.

## Procena za fiksnu turu

Koliko precizno uz isti broj simulacija ili slično vreme računanja možemo proceniti trajanje i rizik kašnjenja na fiksnoj turi? Ogled koristi smer Trg republike → Skadarlija → Tašmajdan → Muzej Nikole Tesle → Slavija. Rok iznosi 3000 s. U svakoj simulaciji pratimo šest turista. Vreme putovanja uključuje čekanje i kretanje. Vreme poseta utiče na susrete sa gužvom i oduzima se od trajanja putovanja.

Za proveru izbora redosleda program dodatno primenjuje optimizator na matrice istih scenarija. Rezultati optimizacije su trening procene. Statističko poređenje metoda uvek koristi prethodno zadatu rutu, bez biranja pobednika na tim podacima.

## Kako se generiše potražnja

Ninin `plain_scenarios` pravi po jedan mt19937_64 iz ulaznog seeda i apsolutnog indeksa scenarija. Devet koordinata potiče iz uzastopnih 53-bitnih uniformnih izvlačenja na [0,1). Zajedničke transformacije ostaju u `scenario_generator.cpp`.

| Koordinate, redom od 0 | Uloga i podrazumevani model |
|---|---|
| 0 | Nivo potražnje za saobraćaj u pozadini, množilac 0,65 / 1 / 1,6 sa verovatnoćama 0,25 / 0,50 / 0,25 |
| 1, 2, 3 | Posebni faktori stopa dolazaka pešaka, automobila i biciklista. CV pre odsecanja 0,20 / 0,15 / 0,15, granice 0,5–2 |
| 4, 5, 6, 7 | Posebni faktori srednjih brzina pešaka, turista, automobila i biciklista. CV 0,05, granice 0,85–1,15 |
| 8 | Faktor trajanja posete, CV 0,30, granice 0,5–2. Negativno osnovno trajanje zadržava vrednost iz kataloga |

Koordinate 1–8 imaju zasebne odsečene lognormalne faktore. Za CV c, σ² = log(1+c²) i μ = −σ²/2. Generator preslikava U u interval između vrednosti funkcije raspodele na donjoj i gornjoj granici, zatim primenjuje inverznu normalnu raspodelu i eksponencijalnu funkciju. Srednja vrednost faktora je 1 pre odsecanja. Za brzine važe i fizičke granice konfiguracije. Model potražnje je sintetički.

Nivo potražnje zajednički menja tri stope i tako ih povezuje. Simulator zatim generiše dolaske, putanje i individualne brzine svojim seedom. Turisti su fiksna probna grupa. Stratifikacija direktno po broju turista zato ne bi razdvojila ove scenarije. Ako varijansu dominantno određuje brzina hoda, stratifikacija po potražnji može doneti malu ili nikakvu korist.

## Dizajn uzorka

- **Plain** koristi izvornih devet koordinata po scenariju.
- **Antithetic** koristi U i 1−U kroz svih devet koordinata i različite interne seedove simulatora. Parovi su susedni, počev od indeksa 0. Za sredinu su statističke jedinice proseci parova.
- **Stratified** menja samo koordinatu 0 pre poziva `make_inputs`. Za stratum h daje joj vrednost aₕ + (bₕ−aₕ)U. Gornja granica je isključena pri generisanju, uz zaštitu od zaokruživanja. Tačka 1 pripada poslednjem stratumu u modelu. Ostalih osam koordinata prolazi kroz iste transformacije. Nema kombinovanja sa parovima.

Podrazumevane granice su [0, 0,25, 0,75, 1], odnosno stratum 0 je nizak, 1 normalan, 2 visok. YAML lista `comparison.boundaries` mora strogo rasti od 0 do 1. Verovatnoća Wₕ je dužina intervala. Ako je navedena i lista `probabilities`, mora se slagati sa dužinama. Promena podele latentnog intervala ne menja raspodelu potražnje u `monte_carlo.distributions`. Kod drugačijih granica jedan stratum može obuhvatiti više nivoa potražnje, zato su u CSV-u odvojeni identifikator stratuma i ostvareni nivo.

Alokacija prvo garantuje dva uzorka po stratumu u dva prolaza. Pri dodavanju i-tog uzorka (i počinje od 1) bira se najveći manjak iWₕ − nₕ, a kod izjednačenja prvi indeks. Tako su prefiksi ugnježdeni i svaki dodatni scenario košta tačno jedan poziv simulatora. Za procenu same sredine API dozvoljava minimum jedan po stratumu uz `require_variance=false`. Tada je standardna greška nedostupna ako bilo koji stratum ima samo jedan uzorak. Zajednički program traži rastuće parne veličine da očuva parove, najmanje 4 za antitetički i 2H za H stratuma. Sam alokator podržava i neparne veličine.

| N | Niska | Normalna | Visoka |
|---:|---:|---:|---:|
| 8 | 2 | 4 | 2 |
| 20 | 5 | 10 | 5 |
| 28 | 7 | 14 | 7 |
| 50 | 13 | 25 | 12 |
| 100 | 25 | 50 | 25 |
| 200 | 50 | 100 | 50 |
| 280 | 70 | 140 | 70 |

Svakom ishodu u stratumu pripada težina wₕᵢ = Wₕ/nₕ. Zbir težina u stratumu je Wₕ, ukupno 1. Pri N = 50 težine su 0,25/13, 0,50/25 i 0,25/12. Pri N = 280 svaka je 1/280. Za svaki prefiks program ponovo računa težine. Prefiksi iste replikacije međusobno su zavisni.

## Šta procenjujemo

Neka je Xᵢ prosek vremena svih turista u scenariju i, D rok i μ̂ = Σᵢ wᵢXᵢ = Σₕ WₕX̄ₕ.

| Veličina | Obračun |
|---|---|
| Empirijska varijansa trajanja | Σᵢ wᵢ(Xᵢ−μ̂)². Opis raspodele scenarijskih proseka, bez korekcije za nepristrasnost |
| Varijansa procene sredine | Za stratifikaciju Σₕ Wₕ²sₕ²/nₕ, gde je sₕ² = Σᵢ(Xₕᵢ−X̄ₕ)²/(nₕ−1) |
| Plain i antitetička varijansa procene | s²/N za nezavisne ishode, odnosno s² parskih proseka podeljeno brojem nezavisnih parova |
| SE i približni interval 95% | SE = √Var̂(μ̂), granice μ̂ ± 1,96 SE. Normalna aproksimacija može biti slaba za male ili asimetrične uzorke |
| Kašnjenje scenarija | Σᵢ wᵢ I(Xᵢ>D). Jednakost sa rokom je dolazak na vreme |
| Kašnjenje turiste | Σᵢ wᵢ (broj turista koji kasne u i)/(broj planiranih turista u i). Prvo se bira scenario, zatim ravnomerno turista u njemu. Ako veličina grupe varira, ovo se razlikuje od objedinjavanja svih turista |
| Očekivano prekoračenje | Σᵢ wᵢ max(Xᵢ−D,0) u sekundama. Na vreme završene ture doprinose nulom |
| VaR95 | Najmanji x za koji je zbir masa uz Xᵢ ≤ x najmanje 0,95 |
| CVaR95 | Od najsporijeg ka najbržem akumulira se masa 0,05. Svaki ishod doprinosi vremenom puta manjom od svoje i preostale mase. Zbir se deli sa 0,05 |

Za N = 280 sa jednakim težinama u rep ulazi 14 ishoda. Za N = 8 rep je deo jednog najsporijeg ishoda. Za VaR i CVaR ne izvodimo SE iz formule za sredinu. Između replikacija koristimo cele procene repa pa članovi para ostaju zajedno.

**Nezavršavanje.** Prijavljujemo Σwᵢ I(bar jedan turistički obilazak nije završen) i Σwᵢ (udeo nezavršenih u i). Uključeni su i planirani turisti koji nisu krenuli do kraja simulacije. Ako postoji nepotpun scenario, za taj prefiks ostaju prazna polja trajanja, kašnjenja i rizika, uz sačuvane pojedinačne zapise. Ne uvodimo kaznene sekunde. Razlozi nezavršavanja mogu uključiti cenzurisanje na kraju simulacije. Procene iz matrica ostaju odvojene od opaženih turističkih vremena.

## Seedovi i paralelizacija

Za master M, indeks replikacije r od nule i m = 0, 1, 2 po redosledu metoda, k = 3r+m. Ulazni seed je 2⁶³ + M·2³² + k. Interni seed scenarija i je M·2³² + k·Nmax + i. Program ograničava 3·R·Nmax na 2³². Koristi pozitivan 32-bitni potpisani M. Posebni tokovi po metodi i replikaciji sprečavaju ponovno korišćenje seedova unutar ogleda. Ovo nije CRN eksperiment. Za nezavisnu referencu, trening i proveru rezervisati različite master seedove. Ponovljeno pokretanje istog dizajna sa istim M je reprodukcija. Prelazak sa 5 na 20 replikacija ponavlja prvih 5.

Generator priprema ulaze pre OpenMP petlje. `run_tasks` raspoređuje nezavisne pozive `run_scenario`. Rezultat se upisuje po apsolutnom indeksu, matrica ima jedinstveno ime, a agregacija ide sekvencijalno po ID-u. Redosled metoda se rotira između replikacija. Raspoređivanje niti i simulator ostaju isti.

## Vreme i poređenje

Za metodu i veličinu N merimo zbir vremena generisanja i izvršavanja svih blokova do N, uvećan za statističku obradu baš tog prefiksa. Izvršavanje obuhvata transformacije modela, simulator, čuvanje individualnih zapisa u memoriji i prenos matrica. U režimu legacy to uključuje upis i ponovno čitanje. U režimu export iz Taska 4 matrice se prenose kroz memoriju uz CSV izvoz. Troškovi učitavanja zajedničke mape, izveštajnih CSV fajlova, statistike prethodnih prefiksa i naknadne optimizacije izuzeti su iz poređenja. Protok je N/t. Pojedinačna vremena scenarija ne sabiraju se za paralelno izvršavanje.

Za svaku metriku θ računamo V = Σᵣ(θ̂ᵣ−θ̄)²/(R−1). Ako R < 2 ili nedostaje bilo koja procena, empirijska varijansa ostaje prazna. Za običan MC koristimo indeks 0, a za posmatranu metodu m.

- VRF = V₀/Vₘ
- VR% = 100(1−Vₘ/V₀)
- RE = V₀t̄₀/(Vₘt̄ₘ), gde je t̄ aritmetička sredina izmerenih vremena.

Količnik sa nultim imeniteljem ostaje prazan. Negativan VR% je validan. RE > 1 označava povoljniji proizvod vremena i varijanse. To je procena efikasnosti pri datom N, bez direktnog prekidanja simulacije po isteku budžeta. Za poređenje prema vremenu koriste se izmerene tačke (t̄, V). Metrika ne obuhvata pristrasnost. U Tasku 1 nije bilo zasebne referentne serije. Task 4 računa RMSE prema nezavisnoj MC proceni F sa 1.000 scenarija, uz sopstvenu grešku te reference.

## Pokretanje

Iz korena repozitorijuma na Windowsu sa CMake, Ninja, GCC i OpenMP. Za beogradsku turu potreban je lokalni direktorijum `data/belgrade` sa mrežom i katalogom `attractions_tourist.csv`. Skripta prepoznaje i MinGW i Ninja iz CLion-a.

~~~powershell
cmake -S . -B build-integration -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
cmake --build build-integration --parallel 4
ctest --test-dir build-integration --output-on-failure
./POKRENI_STRATIFIKACIJU.ps1 -Mode smoke -Threads 4
./POKRENI_STRATIFIKACIJU.ps1 -Mode small -Threads 4
~~~

Za kratku proveru dvoklikom koristi `8_STRATIFIKACIJA.bat`. Bez argumenta za niti važi `threads: auto` ili broj iz YAML-a. Za direktno pokretanje može se zadati `./build-integration/compare_mc.exe configs/hpc/stratified_smoke.yaml results/outputs/moj_novi_ogled 4`. Folder mora biti nov.

**Raniji samostalni profil final iz Taska 1** podrazumeva 280 scenarija po metodi i 5 replikacija, ukupno 4200 simulacija. Sa 20 ili 30 replikacija ukupan broj je 16.800 ili 25.200. Pokrenuti samo odabranu varijantu posle procene raspoloživog vremena.

~~~powershell
./POKRENI_STRATIFIKACIJU.ps1 -Mode final -Threads 4
./POKRENI_STRATIFIKACIJU.ps1 -Mode final -Threads 4 -Replications 20
~~~

## Izlazi

Svaki novi folder u `results/outputs/` ima kopiju YAML-a i matrice po metodi, replikaciji i seedu. Seedove čitati kao tekst ili neoznačene 64-bitne cele brojeve zbog preciznosti.

| Fajl | Sadržaj |
|---|---|
| scenarios.csv | Jedan red po pozivu simulatora, svih devet koordinata, stvarni nivo i množilac, seedovi, težina pri Nmax i putanja matrice |
| tourists.csv | Jedan red po turisti. Veza je (method, rep, scenario_id) |
| strata.csv | Raspodela, težina, sredina, uzoračka varijansa i doprinos po stratumu za svaki N |
| replications.csv | Procene i komponente vremena za svaku metodu, replikaciju i N |
| comparison.csv | Varijanse između replikacija, VRF, VR% i RE po metrici |
| routes.csv | Ponderisani ciljevi i rizik redosleda iz matrica za Nmax. Prazne procene označavaju nedostupnu rutu |

Za ponovno računanje prefiksa uzeti `scenario_id < N` i težine iz `strata.csv` za odgovarajuće rep, n i stratum_id. Za plain i antithetic koristiti 1/N. Zajednički identifikator 0 kod te dve metode predstavlja ceo prostor. Za ponderisanu optimizaciju koristi se `compare_mc` koji prosleđuje težine u redosledu matrica. Raniji samostalni `optimize_route` pri direktnom čitanju samih matrica podrazumeva jednake težine. Ne koristiti ga za nejednake težine bez metapodataka.

Provere i izmereni rezultati navedeni su u [izveštaju o implementaciji](TASK1_IZVESTAJ.md).

## Task 2 | Koliko poziva treba za zadatu preciznost sredine?

Program `adaptive_mc` meri trajanje iste unapred uređene pešačke ture kao u Tasku 1. U svakoj replikaciji poredi tri metode sa fiksnim i sa adaptivnim brojem poziva. Varijabla X je prosečno vreme kretanja sa čekanjem za šest turista u scenariju, bez vremena poseta. Rok je 3000 s. Cilj se odnosi samo na sredinu E[X]. Za rezultate, komande i ograničenja videti [izveštaj za Task 2](TASK2_IZVESTAJ.md).

### Izbor glavnog uzorka

1. Izvršiti unapred zadat pilot. Izračunati uzoračke varijanse nezavisnih jedinica, sa imeniteljem broj jedinica umanjen za jedan.
2. Odrediti glavni N na osnovu pilota i granica budžeta. Zamrznuti plan pre generisanja novog uzorka.
3. Na novom uzorku ponovo izračunati procenu sredine, SE, interval i rizik. Prijaviti pogodak ako je z·SE ≤ ε. Promašaj završava replikaciju bez dodatnih simulacija.

Za centralni interval nivoa c koristimo z = Φ⁻¹((1+c)/2), uz z = 1,96 za 95%. Interval je μ̂ ± z·SE, a SE = √V za procenjenu varijansu sredine V. U planiranju se u sledeće izraze unose pilot varijanse. Ostvarena preciznost koristi varijanse iz glavnog uzorka.

| Metoda | V i broj poziva |
|---|---|
| Obična | V = s²/N. Traženi N = ⌈z²s²/ε²⌉. |
| Antitetička | Za Zᵢ = (Xᵢ + Xᵢ*)/2 i M parova važi V = s²_Z/M. Tražimo M = ⌈z²s²_Z/ε²⌉, odnosno 2M poziva. Svaki član zadržava poseban interni seed. |
| Stratifikovana | μ̂ = Σ Wₕ X̄ₕ i V = Σ Wₕ²sₕ²/nₕ. Početna procena N = ⌈z² Σ Wₕsₕ²/ε²⌉. Binarna pretraga proverava stvarni plan i traži najmanji N za koji z√V ≤ ε. |

Granice latentne uniforme i mase čitaju se iz YAML-a. Za podrazumevane intervale [0, 0,25), [0,25, 0,75) i [0,75, 1) mase su 0,25, 0,50 i 0,25. Proverava se da svaka masa odgovara dužini svog intervala. Plan iz Taska 1 uvećava po jedan nₕ bez smanjenja ostalih, pa predviđena poluširina ne raste sa N. Scenario ima težinu Wₕ/nₕ. Svaki stratum mora imati bar dva ishoda. Za običan MC potrebna su dva ishoda, za antitetički dva cela para.

`pilot_n` se plaća pri svakoj adaptivnoj replikaciji. Raspoloživi maksimum za glavni uzorak je `max_total_n − pilot_n`. Donja granica je max(min_main_n, minimalan broj poziva za metodu). Za parove minimum zaokružujemo naviše, a maksimum naniže na paran broj. Neizvodljiv plan se odbija. Pri nultoj pilot varijansi izvršava se minimum uz upozorenje. Kada zahtev premaši maksimum, koristi se najveći validan N i postavlja `budget_limited`. O tome da li je cilj postignut odlučuje tek ostvareni SE. Van budžeta, ako stratifikovana pretraga ne nađe rešenje do max(100000, raspoloživi maksimum), polje `requested_is_lower_bound` označava da je zahtev donja granica. Pretraga unutar budžeta ostaje tačna.

### Tokovi, vreme i izlazi

Za replikaciju r i metod m od nule, k = 4(3r + m) + f. Metode redom nose oznake 0, 1 i 2 za običnu, antitetičku i stratifikovanu. Faze f od 0 do 3 označavaju pilot, glavni uzorak, fiksni uzorak i opcionu kontrolu pri istom ukupnom budžetu. B = master_seed·2³². Ulazni seed je 2⁶³ + B + k, uz lokalni ID scenarija u generatoru. Interni seed je B + k·max(max_total_n, fixed_n) + ID. Proverava se opseg. Tokovi su razdvojeni i kad se izvršeni N menja. Za nezavisne serije sa različitim ε menjati master seed. Seedove iz CSV-a čitati kao tekst ili 64-bitne neoznačene cele brojeve.

Vreme faze je zbir vremena generisanja, izvršavanja bloka u realnom vremenu i statističke obrade. Pilot uključuje izbor N. Svi koriste isti `run_tasks`, `run_scenario`, devet koordinata i zapise turista. Prenos matrica prati izabrani režim izvršavanja. Učitavanje zajedničke mreže i izvoz CSV izveštaja su izvan merenja. Ne sabirati vremena paralelnih scenarija. Redosled metoda rotira po replikacijama, a redosled fiksnog i adaptivnog merenja se menja. Za svaku metodu koristimo aritmetičke proseke vremena i broja poziva kroz replikacije.

- Ubrzanje je T̄_fiksno / T̄_adaptivno.
- Ušteda vremena je 100·(1 − T̄_adaptivno / T̄_fiksno) %. Ušteda poziva je 100·(1 − N̄_ukupno / N_fiksno) %.
- Opcija `-Matched` pokreće i nezavisan fiksni uzorak od N_pilot + N_glavni poziva. Njegov trošak je zaseban.

Svaka proba dobija nov folder u `results/outputs` i kopiju konfiguracije. Direktan argument za niti ima prednost nad YAML-om. Stvarni broj postavljenih niti je u `replications.csv`.

| Fajl | Sadržaj |
|---|---|
| `units.csv` | Metoda, replikacija, faza, seedovi, stratum, masa, broj poziva i nezavisnih jedinica, sredina i uzoračka varijansa jedinica. |
| `replications.csv` | Približni i traženi N pre minimuma i limita, izvršeni N, prognoza pri izvršenom N, interval, stvarna poluširina, status, rizik i vremena. |
| `comparison.csv` | Broj potpunih pokušaja, broj ograničenih budžetom, uspesi među pokušajima, prosečne metrike, varijansa sredina između replikacija za najmanje dve replike i uštede. |
| `metoda/replikacija/faza/` | `scenarios.csv`, `tourists.csv` i `matrices/seed_*.csv`. Faza je pilot, main, fixed ili matched. ID scenarija važi unutar faze. |

Ako neki turista ne završi turu, čuvaju se pokazatelji nezavršenosti i prazna polja za nedostupne procene. `pilot_incomplete` prekida izbor N, `main_incomplete` isključuje procenu trajanja. Za potpun uzorak status je `target_met` ili `target_missed`. Zbirne procene trajanja i rizika ostaju prazne kod nepotpunih serija. Uštede se prikazuju samo za potpune serije obe politike.

Pokrivenost je udeo intervala koji sadrže poznato očekivanje. Udeo intervala sa poluširinom do ε meri drugi događaj. Normalna aproksimacija uz malu pilot varijansu ili malo nezavisnih jedinica može dati suviše uske intervale. Preciznost verovatnoće kašnjenja, VaR95 i CVaR95 mora se ocenjivati zasebno. `tail_count` broji scenarije sa doprinosom gornjih 5%, a `tail_mass` je zbir uzete mase sa delimičnim graničnim ishodom. Jedan ishod može nositi ceo rep.

## Task 3 | Merenje skalabilnosti

Za turističku turu sa šest turista isti ulaz može da zahteva različitu količinu posla zavisno od potražnje, kretanja aktivnih učesnika i pretrage mreže. Svaki scenario ima privatno stanje i internu slučajnost. Niti mogu da čitaju istu mrežu i izvršavaju različite scenarije. Izbor broja niti menja trajanje eksperimenta. Izbor plana uzorkovanja menja statistička svojstva procene. Merimo ih odvojeno. [Izveštaj za Task 3](TASK3_IZVESTAJ.md) sadrži rezultate, grafikone i plan narednih merenja.

### Granice merenja

Svaki pokušaj pokreće nov proces u režimu Release. Za isto N i metod pre paralelnog regiona nastaje identičan blok pomoću `sampling_plan` i `draw_block`. Master seed, prvi interni seed, ID i koordinata određuju svaki scenario. Uvećanje N čuva prefiks običnog MC. Ponovno merenje vremena istih scenarija nije nova statistička replikacija.

- `total_wall_time_s` obuhvata učitavanje mreže, generisanje, paralelni blok, agregaciju, statistiku, optimizaciju i izvoz poslovnih rezultata. Izvan su pokretanje procesa, čitanje konfiguracije, formiranje korenskog direktorijuma, kontrolni zbir i dijagnostički izveštaji.
- `batch_s` meri poziv `run_monte_carlo` sa kreiranjem direktorijuma matrica kada je potrebno, proverom seedova, izvršavanjem i proverom redosleda. Posao po scenariju obuhvata pripremu, simulaciju i matricu. Taj deo odgovara ranijem benchmarku.
- `scenario_sum` je zbir lokalnih trajanja. Vremena inicijalizacije obuhvataju pripremu šablona puteva. Vremena simulacionih koraka obuhvataju popunjenost, gustinu, kretanje pešaka i intervalno prikupljanje kašnjenja. Merenje kašnjenja uključuje i završnu normalizaciju. Izračun matrice obuhvata njene putanje i pripremu direktnih vrednosti. Upis i čitanje mere se zasebno. Zbirovi podfaza se preklapaju sa roditeljskim fazama.
- `-NoProfile` gasi detaljne dodatne tajmere u scenariju. Ostaju raniji osnovni tajmeri, vremena na nivou bloka i obračun po niti. Za procenu troška koristimo zasebnu seriju `overhead`.
- Za opterećenje niti koristimo zbir trajanja njenih zadataka. Neravnoteža je maksimum tih zbirova podeljen prosekom svih niti tima, uključujući prazne niti. Vrednost 1 znači jednak izmeren rad. Ovo nije procenat hardverske iskorišćenosti.

### Metodologija poređenja

Za svaki N, način rada i broj niti računamo medijanu, aritmetičku sredinu, uzoračku standardnu devijaciju kad postoje bar dva merenja, minimum, maksimum i interkvartilni raspon od četiri merenja naviše. Redosled se obrće u svakom drugom krugu. Warm-up ima sopstvene redove i izostavlja se iz statistika. Zbog zasebnih procesa zagreva sistemske keševe, dok svako merenje ponovo učitava mrežu.

| Pitanje | Pokazatelj iz medijana T |
|---|---|
| Jako skaliranje sa istim N | S(p) = T(1,N)/T(p,N), E(p) = S(p)/p |
| Približno slabo skaliranje | N = p·N₀ i E_w(p) = T(1,N₀)/T(p,p·N₀) |
| Protok | N/T(p,N) scenarija u sekundi |
| Ista mašina, broj niti i scenariji | Ubrzanje izmene = T_pre/T_posle. Ušteda u procentima = 100·(1 − T_posle/T_pre) |

Za slabo skaliranje broj scenarija po niti ostaje isti, trajanje svakog scenarija varira. Ako nema merenja na jednoj niti, odgovarajući odnosi ostaju prazni. Ubrzanje izostavljanjem matrica ne porediti sa ubrzanjem istog kompletnog posla.

### Paralelnost i statistička efikasnost

Za poređenje metoda koristiti `adaptive_mc` sa istim fiksnim N na jednoj niti i na izabranom p. U svakoj seriji dobijaju se sva tri fiksna i tri adaptivna slučaja. Kontrola `-Matched` troši isti broj poziva kao adaptivna replikacija. Za pilot 20 i 40 odvojiti serije i seedove. Trošak glavnog uzorka i pilota sabira se, a preciznost se računa samo iz glavnog uzorka.

Alat `tools/compare_hpc_sampling.py` analizira serije iz Taska 2. Referenca je obični fiksni MC iz prvog foldera. Relativna računska efikasnost je odnos proizvoda empirijske varijanse sredina i prosečnog vremena za referencu i posmatranu metodu. Vrednost iznad 1 pokazuje povoljniji izmereni odnos varijanse i vremena. Potrebne su potpune, nezavisne replikacije, bar dve i pozitivna varijansa za pouzdan količnik. Ne spajati iste seedove iz ponovljenih merenja kao dodatne replikacije.

Za poređenje na sličnom vremenu unapred odabrati budžet i toleranciju, npr. 5%. Iz nezavisne kratke probe proceniti potreban broj poziva, pa izmeriti nove replikacije na tom unapred fiksiranom planu. Kolona `within_time_budget_band` označava poklapanje prosečnog vremena sa zadatim opsegom. Ona ne izjednačava različita vremena interpolacijom. Proveriti stvarnu poluširinu, pogotke, rizik i nezavršenost. Uslovi poređenja moraju imati isti računski posao, mašinu, rok i način čuvanja matrica.

## Task 4 | Povezana evaluacija

[Plan pre merenja](TASK4_PLAN.md) razdvaja ponovljena merenja brzine na istom ulazu od statističkih replikacija sa različitim seedovima. [Kratka provera](TASK4_SMOKE.md) prati simulator, uzorkovanje i izbor rute do nezavisne validacije. Za kombinovano poređenje uzima se stvarni ukupni broj poziva unapred izabrane antitetičke adaptivne politike, uključujući pilot. Odnosi vremena računaju se iz neposrednih merenja.

Rok od 3.000 s primenjuje se zasebno na pojedinačne turiste, na prosek po simuliranom scenariju i na zbir vremena deonica za odabrani redosled u matrici. Pri poređenju redosleda sve metode dobijaju iste matrice po skupu. Izbor se zaključava pre validacije. Poređenje sa početnim redosledom pokazuje korist preuređivanja. Poređenje sa optimumom za λ = 0 izdvaja doprinos rizika. U kratkoj proveri promena λ nije promenila optimalni redosled.

### Rezultati standardne kampanje

[Završna tabela i metodologija](TASK4_IZVESTAJ.md) objedinjuju performanse, preciznost i kvalitet odluke. Među testiranim budžetima antitetička metoda dostigla je poluširinu do 30 s u 10/10 replikacija već sa 100 poziva, a obična sa 200. Ušteda adaptivne antitetičke metode pri istoj granici i pilotu 20 praćena je sa tri promašaja u pet pokušaja. Za pet međustanica izbor redosleda menja rezultat, a promena težine rizika zadržala je isti optimum. Za poređenja koristiti [tabele standardne serije](../results/figures/task4/) bez sabiranja sa minimalnom serijom.

### Eksperimentalni uslovi i rezultati

Standardna serija na Intel Core Ultra 9 185H (16 jezgara, 22 logička procesora, 31,46 GiB RAM) koristila je Windows 11, mrežno napajanje, Balanced, GCC 15.2.0, C++17 Release, OpenMP 4.5 i Python 3.14.0. Sačuvano je [40.705 poziva u 108 koraka](../results/figures/task4/checks.json). Preliminarna merenja iz [Taska 1](TASK1_IZVESTAJ.md), [Taska 2](TASK2_IZVESTAJ.md) i [Taska 3](TASK3_IZVESTAJ.md) opisuju razvoj metode. Koristimo samo završnu standardnu seriju za poređenje.

Za 28 scenarija u optimizovanom režimu prelazak sa 1 na 22 niti daje 8,03× za MC blok i 4,10× za ceo ogled. Za 112 scenarija dobijamo 7,07× i 5,59×. Učitavanje mreže ima manji relativni uticaj pri većem N. Efikasnost bloka na 22 niti iznosi 36,48% i 32,16%. To su medijane tri vremena po konfiguraciji sa istim ulazima. Pri N = 28 i 22 niti kombinovane memorijske izmene i prenos matrica skraćuju blok za 22,20%, a ceo ogled za 9,83%. Posebno poređenje K1 za prosečno 64,8 poziva i pet replikacija daje 8,90× za optimizovani paralelni običan MC prema polaznom serijskom. Taj odnos obuhvata računanje bez učitavanja mreže. [Izvorne medijane](../results/figures/task4/scaling.csv) · [Kombinovane kontrole](../results/figures/task4/combined.csv)

Za N = 280 ponovo smo izračunali smanjenje empirijske varijanse preko deset nezavisnih replikacija po metodi. Brojevi u tabeli su promene varijanse procene u odnosu na običan MC. Vrednosti za verovatnoću ne predstavljaju promene udela zakasnelih turista.

| Statistika na fiksnoj turi | Antitetička | Stratifikovana |
|---|---:|---:|
| Sredina | 76,21% | 13,76% |
| P(X > 3.000 s) | 49,54% | −25,02% |
| CVaR95 | 11,46% | 30,53% |

Izvor je [tabela replikacija](../results/figures/task4/mc_replications.csv), kolone mean_s, p_late i cvar95_s. Za sredinu su relativne efikasnosti 4,20 i 1,16, a za CVaR95 1,13 i 1,43. Pri N = 20 i 50 stratifikacija po potražnji daje veću varijansu procene sredine od običnog MC. [Nezavisna referenca](../results/figures/task4/reference.csv) sa 1.000 novih scenarija daje 3.068,58 s uz SE 5,38 s.

[Adaptivno poređenje](../results/figures/task4/adaptive.csv) koristi limit 280 poziva. Sa pilotom 20 i ciljem 30 s obična metoda troši prosečno 196 poziva i dostiže cilj 5/5 puta. Kod antitetičke metode pilot traje 2,21 s od ukupno 7,25 s, a poluširina je u proseku 35,18 s. Ušteda od 75,90% vremena prema fiksnoj antitetičkoj kontroli praćena je sa 2/5 pogodaka. Sa pilotom 40 iste metode pri istom cilju trošak pilota je 3,20 s od 6,49 s, opet uz 2/5 pogodaka. Za običnu metodu pri najstrožem cilju 20 s sa pilotom 20 nijedan adaptivni pokušaj nije uspeo. Neizvesnost pilot-varijanse i gornji limit su dva različita razloga za promašaj. Pet replikacija daje ograničenu sliku pouzdanosti.

### Redosled i rizik

Na treningu od 280 nezavisnih matrica za tri međustanice izvorna ruta je već optimalna. Za pet međustanica, uz CVaR95 i λ = 1, najbliži sused ima 48,62% veći cilj od minimuma. Nakon 2-opt redosled odgovara iscrpnoj pretrazi sa 37 prema 120 evaluacija. Na 280 novih matrica prosečna procena trajanja pada sa 9.684,51 na 6.002,13 s (38,02%), a CVaR95 sa 10.650,67 na 6.600,95 s. Za obe veličine ispitani λ (0, 0,5, 1 i 2) i oba kriterijuma daju isti optimalni redosled. Prema tome, na ovom skupu vidimo korist promene redosleda, bez dodatnog dobitka od menjanja λ. Za dužu turu svi redosledi kasne na svim matricama pri izvornom roku od 3.000 s. Taj rok ostaje u [rezultatima Taska 4](../results/figures/task4/route_scores.csv).

## Task 5 | Direktna validacija redosleda

Za pet međustanica zadržali smo početni redosled, optimum preuzet iz treninga i rešenje najbližeg suseda. [Protokol](../configs/hpc/task5_routes.yaml) unapred određuje 20 novih uparenih scenarija, horizont od 18.000 s i rok od 9.600 s za vreme putovanja, blizu sredine početne ture na treningu. Svaki redosled dobija istih šest turista po scenariju. Završeno je svih 360 planiranih obilazaka. Jedinica poređenja je scenario, pa imamo 20 parova po poređenju.

U [punoj simulaciji](../results/figures/task5/summary.csv) sredine su 165,06 min za početnu, 101,75 min za izabranu i 152,12 min za najbližeg suseda. Izabrana ruta štedi prosečno 63,31 min (38,35%). Prosečne razlike punog simulatora i odgovarajućeg zbira po zajedničkoj matrici iz početne simulacije su +56,54 s, +53,97 s i +122,21 s. Poređenje sa tih 20 novih matrica odvaja razliku načina ocenjivanja od promene uzorka. [Uparena vremena](../results/figures/task5/paired.csv) · [Detalji validacije](TASK5_IZVESTAJ.md)

## Diskusija i zaključak

1. Paralelizacija nezavisnih scenarija smanjuje vreme do odluke. Trošak učitavanja, razlike u trajanju scenarija i ograničeni hardver sprečavaju idealno skaliranje. Povećanje broja niti ne povećava statistički uzorak.
2. Odabir metode zavisi od statistike. Kod sredine su se u većim uzorcima izdvojili antitetički parovi. Za CVaR95 pri 280 poziva veći dobitak ima stratifikacija. Pri adaptaciji treba izvestiti broj uspešnih pokušaja zajedno sa vremenom pilota.
3. Matrice omogućavaju brzu proveru permutacija. Na ispitanoj instanci pun simulator zadržava prednost izabranog redosleda. Jedna instanca ne garantuje kvalitet 2-opt za druge lokacije, a poređenje tri kandidata ne dokazuje globalni optimum u punom simulatoru.

Mreža je stvarna, a intenziteti, brzine, semaforske faze i trajanja poseta su modelske pretpostavke. Potrebna su terenska merenja za kalibraciju. Dvadeset scenarija ne pruža stabilnu procenu ekstremnih kašnjenja. Nula prekoračenja za izabrani redosled znači da ih u ovom uzorku nije bilo. Merenja na jednom računaru ne određuju optimalan broj niti za drugi računar.

## Literatura i podaci

- A. B. Owen, [Variance reduction, poglavlje 8](https://artowen.su.domains/mc/Ch-var-basic.pdf). Uzorkovanje i efikasnost procena.
- R. T. Rockafellar i S. Uryasev, [Optimization of Conditional Value-at-Risk](https://sites.math.washington.edu/~rtr/papers/rtr179-CVaR1.pdf). Rizik u gornjem repu raspodele.
- G. A. Croes, [A Method for Solving Traveling-Salesman Problems](https://doi.org/10.1287/opre.6.6.791), 1958. Lokalna poboljšanja redosleda.
- OpenMP Architecture Review Board, [OpenMP Application Programming Interface 4.5](https://www.openmp.org/wp-content/uploads/openmp-4.5.pdf).
- [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), ODbL. [Poreklo i priprema lokalnog snimka](PODACI.md) i [raniji rad o validaciji simulatora](izvestaj_simulatora.md).
