# Task 3 | Profilisanje i skaliranje FineTech-a

Preliminarna merenja. Završne medijane pri istim konfiguracijama prikazane su zasebno u [Tasku 4](TASK4_IZVESTAJ.md).

27.12.2026. · Grana `milica/integracija` · polazni commit `241a3d7733c585c205ddcb7da89a36fe3c9c7f30`

**Najveću ponovljenu korist donelo je smanjenje privremenog rada u simulatoru i kopiranja pri traženju puteva.** Uz osam scenarija i osam niti ta varijanta skratila je medijanu bloka za 25,2%. Kombinovana varijanta sa izvozom identičnih CSV matrica skratila je blok za 27,0%, a ceo ogled za 7,4%. Učitavanje mreže je veliki fiksni trošak kratkog ogleda.

Na većem od dva kratka problema, sa 28 scenarija, najbrži ceo ogled izmeren je na **16 niti** (5,13 s), a najbrži blok na **22 niti** (2,40 s). Za tu seriju postoji samo jedno merenje po tački. Za narednu proveru preporuka je poređenje 16 i 22 niti sa `dynamic,1`. Veličina problema i način korišćenja mreže određuju koji rezultat je relevantan.

![Ubrzanje za 28 istih scenarija](../results/figures/task3/speedup.png)

## 1. Računar, verzije i posao

| Stavka | Izmereno ili zadato |
|---|---|
| Računar | Dell Inspiron 14 Plus 7440 prema opisu projekta. Intel Core Ultra 9 185H prema sistemu |
| Topologija | Windows prijavljuje 16 jezgara. Šest je klase efikasnosti 1 sa SMT-om i deset klase 0 bez SMT-a. To odgovara grupama P i E. Nije razdvajano podgrupisanje E jezgara. |
| Logički procesori | Windows 22, OpenMP 22. Broj stvarnih niti proveren u regionu. |
| Memorija i OS | 31,46 GiB vidljivo sistemu, Windows 11, 10.0.26300 |
| Napajanje | AC, Balanced. Bez pouzdanog merenja temperature, frekvencije, učestalosti promašaja keša i pozadinskog CPU opterećenja. |
| Build | CMake, Ninja, Release, GNU C++ 15.2.0, C++17, OpenMP 4.5 (201511), `-O3 -DNDEBUG -fopenmp`, prikazivač isključen |
| Serija | 27.12.2026. od 13.06 do 13.12 po lokalnom vremenu UTC+1 za serije iz Python pokretača. Identifikator mašine `784e20e757df`. Stari rezultat sa dva procesora ostaje zaseban. |

Osnova je kratka pešačka tura od Trga republike preko Skadarlije, Tašmajdana i Muzeja Nikole Tesle do Slavije. Šest turista, horizont 7200 s, korak 0,5 s, interval kašnjenja 120 s, rok 3000 s, devet originalnih ulaza i sintetička potražnja. Skup za običan MC koristi master seed 12345 i interne seedove od 1001. Svaki poziv obrađuje svih 14.400 koraka, završno stanje i 72 usmerena para iz kataloga sa devet lokacija. Tri međustanice daju šest permutacija. Merimo očekivanje scenarijskog proseka trajanja bez poseta. Za optimizaciju ruta koristi se E[T] + λ·CVaR95, λ = 1.

Stara izvršna datoteka, commit, CMake keš i korišćeni YAML čuvaju se lokalno u `results/outputs/hpc_original_241a3d7/`. Prva instrumentirana verzija je u `hpc_instrumented_241a3d7/`. Za merenja nove implementacije korišćen je lokalni radni direktorijum nad tim commitom. `environment.json` beleži stvarni Git status, SHA-256 izvršne datoteke, parametre i vreme. Izmereni program je sačuvan kao `hpc_ablation_t3/profile_hpc_measured.exe`. Posle merenja ispravljen je prikaz prazne putanje za režim bez izvoza. U prvobitnim redovima te varijante relativna putanja pokazuje na direktorijum i treba je zanemariti. Taj režim nije pisao CSV matrice. Izvorni rezultati su sačuvani.

## 2. Arhitektura i provera paralelnosti

Mreža se učitava jednom po procesu i prosleđuje kao konstantna referenca. Generator pripremi ulaze pre paralelnog bloka. `run_tasks` raspoređuje scenarije. Stanje agenata, generator simulatora, posmatrana kašnjenja i matrice pripadaju scenariju. Rezultat i izuzetak upisuju se na indeks zadatka. Posle regiona redosled agregacije određen je indeksom. Jedinstveni seedovi i folderi sprečavaju da dve niti upisuju istu matricu.

| Deo izvornog koda | Paralelnost i ograničenja |
|---|---|
| `src/hpc/parallel_runner.cpp` | Jedan spoljašnji tim, `single` za stvarnu veličinu tima i jedna `omp for` petlja prema izabranoj politici. Podrazumevana je dynamic sa blokom 1. Implicitne barijere posle single i petlje. Prvi izuzetak po indeksu obrađuje se izvan regiona. |
| `src/belgrade/belgrade_sim.cpp` | Dinamička izrada šablona putanja, statička petlja brzina vozila kada nema spoljašnjeg tima. Prelasci i odluke o raskrsnicama ostaju uređeni. Pretraga putanja već koristi thread-local nizove rastojanja i prethodnika uz čišćenje posećenih čvorova. |
| `src/belgrade/attraction_matrix.cpp` | Dinamička petlja po parovima lokacija. Svaki par piše svoj plan i koristi troškove svog scenarija. CSV se serijalizuje po fiksnom redosledu. |
| `src/sim/crowd.cpp` | Petlja ORCA sa dinamičkim blokom 64 koristi privremene bafere po niti. Proračun novih brzina i statičko pomeranje razdvojeni su sinhronizacijom. Tokom MC koristi se serijska grana unutar scenarija. |
| `src/sim/city.cpp` | Dinamička petlja puteva i statička petlja kretanja pripadaju drugom gradskom režimu. Ne ulaze u ovo merenje. |

U ovim aktivnim petljama nema eksplicitnih OpenMP kritičnih sekcija, redukcija ni atomskih direktiva. OpenMP podešavanja se čuvaju i vraćaju i pri izuzetku. Jedna nit ide serijskom putanjom uz unutrašnji limit 1. Spoljašnji tim isključuje dinamičko smanjivanje tima i ugnježdene aktivne regione. Dodatno se proveravaju `omp_in_parallel()` i broj niti u petljama koje se često izvršavaju. Nije uvedena hibridna paralelizacija. Testovi proveravaju reproducibilnost, ali nisu formalni dokaz odsustva svih trka. Ne postoje hardverska merenja koja bi potvrdila lažno deljenje keš linija, zasićenje memorije, termičko usporenje ili raspored pojedinačnih niti po klasama jezgara.

## 3. Polazno merenje i profil

Originalni `run_monte_carlo` je pre izmena zagrejan jednim scenarijem. Mreža je učitana jednom za 2,43 s. U tabeli je samo trajanje bloka sa matricama. Osam istih scenarija, jedno merenje po broju niti, sva poređenja programa prošla su tačno.

| Niti | Blok (s) | Ubrzanje | Efikasnost |
|---:|---:|---:|---:|
| 1 | 5,069 | 1,00× | 100,0% |
| 2 | 3,328 | 1,52× | 76,2% |
| 4 | 1,870 | 2,71× | 67,8% |
| 8 | 1,143 | 4,44× | 55,4% |

Prvi profil pre optimizacije, četiri niti, dao je ukupno 4,647 s. Mreža je trajala 2,654 s, generisanje 0,055 ms, blok 1,989 s, agregacija 0,016 ms, statistika 0,004 ms, optimizacija 0,028 ms i upis rezultata 3,84 ms. Zbir trajanja osam scenarija je 6,325 s, prosek 0,791 s, maksimum 1,018 s. Te vrednosti mere rad na različitim nitima.

| Faza u scenariju | Zbir (s) | Odnos sa drugim merenjima |
|---|---:|---|
| Priprema | 0,00037 | Transformacija ulaza i konfiguracija |
| Inicijalizacija | 0,544 | Uključuje 0,418 s za šablone puteva i turističku putanju |
| Simulacioni koraci | 3,203 | Uključuju 1,091 s za popunjenost i gustinu i 0,692 s za kretanje pešaka u CrowdSim |
| Agregacija kašnjenja | 0,056 | Intervalno sabiranje i završno normiranje. Delimično unutar simulacije |
| Generisanje matrice | 2,425 | Od toga 2,318 s za putanje između lokacija |
| Upis matrice | 0,012 | Formatiranje, upis i zatvaranje CSV-a |
| Čitanje matrice | 0,126 | Otvaranje i parsiranje upravo upisanog fajla |

Udeo upisa i čitanja iznosi oko 2,2% zbirnog trajanja. Ovo uključuje trošak parsiranja i keš operativnog sistema. Iz njega se ne može izdvojiti vreme fizičkog diska. Najveći deo računanja otpada na korake simulacije i pretrage putanja. Učitavanje velike mreže je dominantna serijska faza kratkih proba.

## 4. Izmene i njihovi efekti

1. **Brojači popunjenosti i gustine.** Pre izmena su se dve privremene hash tabele čistile i popunjavale u svakom koraku. Nova putanja u postojećoj strukturi grane čuva poslednji korak i dva brojača, obnavlja ih pri prvoj poseti i ažurira maksimume. Metrike za snimak formiraju se samo kada će se čitati. Brojanje pešaka za model gustine ostaje u svakom koraku. Cena su tri dodatna cela broja po posećenoj grani. Medijana zbira faze pala je sa 1,798 na 0,389 s u varijanti memorije.
2. **Troškovi putanja.** Kopiranje zahteva sa mapom kašnjenja za svaki od 72 para zamenjeno je čitanjem istog konstantnog zahteva uz dva zasebna indeksa. Pretraga i redosled sabiranja su isti. Ova izmena i brojači čine jednu memorijsku varijantu. Zbir vremena putanja pao je sa 2,757 na 2,625 s. Njihov pojedinačni doprinos ukupnom ubrzanju nije izolovan.
3. **Matrica u memoriji.** Jedan proračun putanja daje matricu i po izboru CSV. Legacy ponovo čita CSV. Export čuva isti fajl i direktno predaje matricu optimizatoru. Memory izostavlja fajl. Originalni tok koristi 10 značajnih cifara. Direktni tok namerno primenjuje isto formatiranje i konverziju, kako dodatna preciznost ne bi promenila vezane rezultate. Dijagonala je nula, nedostupne deonice su +∞, jedinica je sekunda. Za direktan prenos imena lokacija moraju biti jedinstvena. Stariji CSV fajlovi se i dalje učitavaju originalnim čitačem.
4. **Raspodela zadataka.** Isti runner prihvata static bez eksplicitnog bloka, dynamic i guided sa pozitivnim blokom. Politike se biraju u istom timu. Globalna politika drugih petlji se ne menja.

### Poređenje sa istim brojem niti

Osam scenarija, osam niti, tri ponavljanja, redosled napred, nazad, napred. Ista instrumentirana Release verzija ima prekidače za polaznu i optimizovane putanje. Ubrzanje implementacije računa se u ovoj seriji prema njenoj polaznoj medijani. Originalna jednokratna proba iz prethodnog odeljka imala je drugačije zagrevanje i granice vremena.

| Varijanta | Blok (s) | Ušteda bloka | Ceo ogled (s) | Ušteda ukupno |
|---|---:|---:|---:|---:|
| Polazna, dynamic 1, legacy | 1,407 | 0% | 4,468 | 0% |
| Samo export | 1,351 | 4,0% | 4,347 | 2,7% |
| Samo static | 1,625 | −15,5% | 4,988 | −11,6% |
| Samo memorijske izmene | 1,052 | 25,2% | 4,291 | 4,0% |
| Memorija, static i export | 1,027 | 27,0% | 4,137 | 7,4% |
| Memorija i static bez izvoza* | 1,068 | 24,1% | 4,102 | 8,2% |

\* Poslednji red podrazumeva drugačiji izlaz. Isključivanje izvoza u ovom ogledu čak je povećalo medijanu bloka u odnosu na kombinovani režim. Za redovnu upotrebu treba sačuvati CSV. Rasponi se preklapaju. Uštede se ne sabiraju, a razlike od nekoliko procenata nisu dovoljne za trajnu promenu politike. Podrazumevani integrisani MC koristi memorijske izmene uz dynamic 1 i legacy. Export je dostupan eksplicitno.

![Medijane i opseg posle pojedinačnih izmena](../results/figures/task3/ablation_8_8.png)

Za dodatnu instrumentaciju pri osam niti imamo dva ponavljanja po režimu. Medijana bloka sa isključenim detaljima je 1,357 s, a sa uključenim 1,370 s, razlika oko +0,96%. Cela putanja meri 4,233 i 4,459 s. Zbog variranja učitavanja mreže i malog broja pokušaja ovo je gruba procena. [Grafikon troška merenja](../results/figures/task3/overhead_8_8.png).

## 5. OpenMP raspodela

Jedan prolaz kroz pet politika na osam niti i osam scenarija. Neravnoteža uključuje niti bez zadatka.

| Politika | Blok (s) | Ceo ogled (s) | Maksimum / prosek rada |
|---|---:|---:|---:|
| static | 1,051 | 3,446 | 1,264 |
| dynamic 1 | 1,101 | 3,610 | 1,291 |
| dynamic 2 | 1,964 | 4,448 | 2,474 |
| dynamic 4 | 3,942 | 7,034 | 4,285 |
| guided 1 | 1,197 | 3,915 | 1,286 |

Najbrži u izdvojenoj proveri bio je static. U ponovljenoj seriji sam static gubi od dynamic 1. Za N = p sa blokom 1 svaka nit može dobiti samo jedan scenario pre nego što su svi dodeljeni. Dynamic 4 pravi samo dva paketa. Zaista su radile dve niti po četiri zadatka, a šest je ostalo prazno. To objašnjava veliko usporenje. Manji blok povećava broj dodela i daje više prilika da slobodna nit preuzme posao. Trošak pojedinačne dodele nije izolovano meren. [Poređenje raspodela](../results/figures/task3/schedule_8_8.png).

Na jednoj niti u optimizovanoj seriji N = 28 proseci scenarija su 0,515 s za nisku potražnju (7), 0,600 s za normalnu (10) i 0,745 s za visoku (11). To objašnjava zašto isti broj zadataka po niti ne garantuje isto vreme. I ostali stohastički ulazi se razlikuju između tih grupa.

## 6. Skaliranje

U sledećim serijama koristi se optimizovana memorija uz dynamic 1 i export. Za N = 28 svako p je mereno jednom. Ubrzanje i efikasnost računati su unutar iste serije.

| Niti | Ukupno (s) | Blok (s) | Ubrzanje ukupno / blok | Efikasnost ukupno / blok | Scenariji/s ukupno / blok |
|---:|---:|---:|---:|---:|---:|
| 1 | 20,623 | 17,804 | 1,00 / 1,00 | 100% / 100% | 1,36 / 1,57 |
| 4 | 7,535 | 4,805 | 2,74 / 3,70 | 68,4% / 92,6% | 3,72 / 5,83 |
| 8 | 6,127 | 3,336 | 3,37 / 5,34 | 42,1% / 66,7% | 4,57 / 8,39 |
| 16 | 5,131 | 2,543 | 4,02 / 7,00 | 25,1% / 43,8% | 5,46 / 11,01 |
| 22 | 5,478 | 2,401 | 3,76 / 7,41 | 17,1% / 33,7% | 5,11 / 11,66 |

Na 22 niti blok je za 0,141 s kraći nego na 16, ali učitavanje mreže traje 3,071 naspram 2,582 s. Ceo ogled je zato sporiji. Nema dokaza da je ovo trajna posledica broja niti. Zbir trajanja scenarija raste sa 17,79 na 39,23 s, dok se njihov blok skraćuje. Mogući uticaji su razlike u jezgrima, frekvenciji, raspoređivanju i memoriji. Prikupljeni podaci ne razdvajaju te uzroke.

Za N = 8, po dva ponavljanja, medijane bloka na 1, 2, 4 i 8 niti iznose 5,328, 3,136, 1,942 i 1,396 s. Najbolji rezultat ove serije je osam niti sa 3,82× za blok i 1,79× ukupno. Na osam niti N = 28 ostvaruje veće ubrzanje nego N = 8. U zasebnom paru merenja sa osam niti, povećanje N sa 8 na 28 promenilo je blok sa 0,984 na 3,664 s i ukupno vreme sa 3,681 na 6,429 s.

**Približno slabo skaliranje.** Četiri scenarija po niti, jedno merenje po tački. Ulazi čine sve duže prefikse i različito su zahtevni.

| Niti | N | Ukupno (s) | Blok (s) | Slaba efikasnost ukupno / blok |
|---:|---:|---:|---:|---:|
| 1 | 4 | 5,713 | 2,533 | 100% / 100% |
| 2 | 8 | 6,416 | 3,346 | 89,0% / 75,7% |
| 4 | 16 | 5,856 | 2,791 | 97,6% / 90,8% |

[Trajanje](../results/figures/task3/time.png) · [Jako skaliranje](../results/figures/task3/strong.png) · [Efikasnost](../results/figures/task3/efficiency.png) · [Protok](../results/figures/task3/throughput.png) · [Slabo skaliranje](../results/figures/task3/weak.png) · [Veličina problema](../results/figures/task3/size_8.png) · [Rad po nitima](../results/figures/task3/work.png) · [Faze](../results/figures/task3/phases.png)

## 7. Provera korektnosti i preciznost

- **A i B.** Provereni su serijska putanja, više niti, stvarna veličina tima, najviše jedan aktivan nivo, vraćanje podešavanja, po jedna obrada svakog indeksa i prosleđivanje izuzetaka. Promene politika i blokova sa istim N daju isti kontrolni zbir.
- **C.** Na maloj mreži testirane su sve tri putanje matrica, redosled, nulta dijagonala i nedostupne deonice. Provereni su maksimumi redova i popunjenosti i identičan CSV zagušenja. Za 332 izvezene matrice koje imaju odgovarajući fajl u početnom skupu potvrđena je identičnost bajt po bajt.
- **D, E i F.** Testovi porede početnu serijsku i optimizovanu paralelnu putanju. Očuvani su stohastički ulazi, seedovi, parovi, pripadnost stratumima, težine, matrice, zapisi turista, statistika, redosled i cilj optimizatora. U adaptivnom testu poklapaju se pilot, odluka o N, glavni uzorak i status. Nije uvedena nova tolerancija.
- **G.** Kompletan Release build i 20/20 CTest testova, uključujući `hpc_profiles`, testove mapa i prethodne zadatke. Provereni su PowerShell pokretač, odvojeni warm-up, generisanje PNG i SVG grafikona i obračun statističkih serija na sintetičkim rezultatima.

Kampanje Python pokretača imaju 46 merenih pokušaja i 492 poziva simulatora, uz odvojeni warm-up od osam poziva. U 37 običnih proba sa N = 8 dobijen je isti kontrolni zbir. Isti rezultat je dobijen i unutar svih šest proba sa N = 28. U kontrolni zbir ulaze semantički podaci o scenarijima, individualni ishodi, kontrolna suma stvarnih matrica sa redosledom lokacija, statistika i redosledi ruta. Vreme i putanja izvoza su isključeni. Za N = 8 tačan optimizator daje J = 6235,536 s i isti redosled kao prethodni program.

Običan MC daje SE od 75,60 s pri N = 8 i 33,60 s pri N = 28, uz poluširine 148,18 i 65,86 s. Pri istom N svi brojevi niti imaju istu preciznost. U ovoj seriji N = 28 sa 16 niti daje najkraće ukupno vreme za drugu preciznost. Ovo ne rangira ostale metode. Za njih su potrebni nezavisni statistički eksperimenti, posebno zbog potcenjivanja varijanse malim pilotom u [Tasku 2](TASK2_IZVESTAJ.md).

## 8. Reprodukcija

Komande se izvršavaju iz korena FineTech-a. Potrebni su lokalni [podaci Beograda](PODACI.md), CMake, MinGW, Ninja i Python 3. Grafikoni koriste Matplotlib. Originalna merenja se nalaze pod `results/outputs/`. Nove probe pokretati sa novim imenom foldera. Sledeća priprema pravi zaseban direktorijum za tekuću seriju.

```powershell
$env:Path = "$env:LOCALAPPDATA\Programs\CLion\bin\mingw\bin;$env:LOCALAPPDATA\Programs\CLion\bin\ninja\win\x64;$env:Path"
cmake -S . -B build-integration -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
cmake --build build-integration --parallel 4
ctest --test-dir build-integration --output-on-failure
$dir = "results/outputs/repeat_$(Get-Date -Format yyyyMMdd_HHmmss_fff)"
New-Item -ItemType Directory -Path $dir
```

Najkraći ulaz je `10_HPC_PROFILISANJE.bat`. Direktno merenje jednog bloka na četiri niti sa polaznim opcijama pokreće `./build-integration/profile_hpc.exe configs/hpc/hpc_profile_smoke.yaml "$dir/profile4"`. Za egzaktno ponavljanje početne verzije na ovom računaru sačuvani su originalni program i konfiguracija. Izlaz stare aplikacije se mora preusmeriti u nov direktorijum.

```powershell
$old = "results/outputs/hpc_original_241a3d7"
$yaml = [IO.File]::ReadAllText("$pwd/$old/config.yaml").Replace($old,"$dir/original")
[IO.File]::WriteAllText("$pwd/$dir/original.yaml",$yaml)
& "$old/run_monte_carlo.exe" "$dir/original.yaml"
```

U novoj kopiji repozitorijuma bez lokalnih izlaza isti original se dobija zasebnim Release buildom commita `241a3d7`. U njegovom `configs/hpc/integracija.yaml` za ovu probu postaviti `evaluation_scenarios: 0`, `threads: [1, 2, 4, 8]` i promeniti izlazne putanje kao gore. Ranija komanda za integraciju ima i zasebnu evaluaciju, koja je izostavljena iz ovog benchmarka.

Sledeće komande ponavljaju pojedinačne kratke serije. Svaka je nezavisna. Nazivi foldera ovde su kraći nego u [dnevniku merenja](../results/eksperimenti.md).

```powershell
$run = "./POKRENI_HPC_PROFILISANJE.ps1"
& $run -Mode schedule -Threads 8 -OutputDir "$dir/schedule"
& $run -Mode ablation -Threads 8 -Schedule static -Repetitions 3 -OutputDir "$dir/ablation"
& $run -Mode strong -Scenarios 8 -Threads 1,2,4,8 -Variant optimized -IO export -Repetitions 2 -OutputDir "$dir/strong8"
& $run -Mode strong -Scenarios 28 -Threads 1,4,8,16,22 -Variant optimized -IO export -OutputDir "$dir/strong28"
& $run -Mode weak -Threads 1,2,4 -Variant optimized -IO export -OutputDir "$dir/weak"
& $run -Mode size -Threads 8 -Scenarios 8,28 -Variant optimized -IO export -OutputDir "$dir/size"
& $run -Mode overhead -Threads 8 -Repetitions 2 -OutputDir "$dir/overhead"
& $run -Mode smoke -Threads 4 -Scenarios 8 -Warmups 1 -Variant optimized -IO export -Method antithetic -Schedule guided -Chunk 1 -NoProfile -OutputDir "$dir/ps"
py -3 tools/plot_hpc_results.py "$dir/strong28" "$dir/weak" "$dir/size" "$dir/ablation" "$dir/schedule" "$dir/overhead" --out "$dir/plots"
```

Za računar na kome Python launcher nije dostupan može se zadati direktna putanja do `python.exe`. Grafička skripta prihvata i postojeće kampanje, na primer `py -3 tools/plot_hpc_results.py results/outputs/hpc_strong28_t3 --out "$dir/figures"`. Ne prepisuje postojeće grafikone. Izostavlja grafikone bez odgovarajućih podataka. Uz ovaj izveštaj je 12 odabranih grafikona u [PNG i SVG formatu](../results/figures/task3/) i [zbirna tabela](../results/figures/task3/summary.csv).

`-Mode small` koristi 28 scenarija na 1, 4 i 8 niti. `-Mode weak -Scenarios 4` zadaje četiri po niti. `-Mode size -Scenarios 8,28,56 -Threads 8` menja samo N. Za zasebne probe koristiti samo jednu od opcija `-Tourists 12`, `-Demand 1.6` ili `-Stops 2` sa istim ostalim parametrima. Broj međustanica menja i simuliranu turu, dok veličina kataloga za matrice ostaje ista. Za izolovanje solvera zasebno koristiti `optimize_route` sa već sačuvanim matricama i istim ulaznim težinama za običan MC. U novom benchmarku iscrpna pretraga je ograničena na sedam međustanica. Za tri međustanice optimizacija je reda desetina mikrosekundi i pojedinačno vreme je suviše kratko za rangiranje solvera.

Opcije `-Method plain|antithetic|stratified`, `-MasterSeed`, `-Threads`, `-Schedule`, `-Chunk`, `-Variant baseline|optimized` i `-IO legacy|export|memory` definišu zasebnu konfiguraciju. Režimi schedule, overhead i ablation upravljaju sopstvenim skupom varijanti. Za ablation se zadaju politika i blok koje treba porediti sa dynamic 1. Svaki folder sadrži efektivni YAML za svaki pokušaj, metapodatke o mašini i stanju koda, `benchmark.csv`, `summary.csv`, `scenarios.csv`, `threads.csv`, `phases.csv` i pojedinačne rezultate. Faze sa oznakom `wall` i `scenario_sum` tumače se prema [metodologiji](ISTRAZIVANJE.md). Arhivirani YAML-ovi pojedinačnih pokušaja imaju stvarni broj niti u `benchmark.threads`, dok odeljak `series` čuva početni predlog.

## 9. Pregled fajlova

| Fajlovi | Svrha |
|---|---|
| `CMakeLists.txt`, `src/hpc/profile_hpc.cpp` | Novi program, metapodaci builda, merenje i validacija, registracija testa |
| `src/hpc/parallel_runner.hpp` i `.cpp` | Raspodela poslova i zaštita od ugnježdenih timova |
| `src/belgrade/belgrade_sim.hpp` i `.cpp` | Lokalni tajmeri, brojači po koraku i deljenje konstantnih troškova putanje |
| `src/belgrade/attraction_matrix.hpp` i `.cpp` | Direktna matrica i opcioni izvoz sa očuvanom preciznošću |
| `src/hpc/monte_carlo.hpp` i `.cpp`, `experiment_io.hpp`, `compare_mc.cpp`, `adaptive_mc.cpp` u istom folderu | Zajedničke opcije, izvršavanje i evidencija I/O režima |
| `configs/hpc/hpc_profile_smoke.yaml`, `hpc_profile_small.yaml`, `hpc_strong_scaling.yaml`, `hpc_weak_scaling.yaml`, `hpc_ablation.yaml` u istom folderu | Šabloni za serije |
| `10_HPC_PROFILISANJE.bat`, `POKRENI_HPC_PROFILISANJE.ps1`, `POKRENI_ADAPTIVNO_UZORKOVANJE.ps1` | Kratka provera, parametri benchmarka i nezavisni izbor veličine pilota |
| `tools/benchmark_hpc.py`, `tools/compare_hpc_sampling.py`, `tools/plot_hpc_results.py`, `requirements.txt` | Kampanje, statistička analiza, grafikoni i beleška o zavisnostima |
| `tests/hpc_profiles.cmake`, `tests/test_monte_carlo.cpp`, `tests/stratified_threads.cmake`, `tests/adaptive_threads.cmake` | Testovi A–G |
| `docs/ISTRAZIVANJE.md`, `docs/INTEGRACIJA.md`, `docs/dnevnik.md`, `docs/TASK3_IZVESTAJ.md`, `results/eksperimenti.md`, `results/figures/task3/` | Metodologija, komande, dnevnik, rezultati i slike |

## 10. Predlog finalnog eksperimenta

Ovaj plan nije pokrenut. Na istom napajanju i uz što manje pozadinskog opterećenja prvo ponoviti po tri merenja i jedno zagrevanje po tački. Koristiti `-Warmups 1 -Repetitions 3 -NoProfile` za merenje brzine u strong ili weak režimu. Za promenljivo vreme povećati broj ponavljanja na pet. Procenjeni red veličine koristi izmereno vreme mreže oko 3 s po pokretanju i linearno uvećanje vremena bloka od N = 28. Nije garancija trajanja.

1. N = 56 na 1, 4, 8, 16 i 22 niti, zatim N = 112 na 8, 16 i 22. Uz iste uslove procena je približno 7–10 minuta za oba skupa. Posebno proveriti static, dynamic 1 i guided na izabranom p pri N > p, jer na osam scenarija razlika politika nije stabilna.
2. Četiri scenarija po niti na 1, 2, 4, 8, 16 i 22 niti i potvrda pojedinačnih izmena na N = 28 pri izabranom p. Računati još oko 5–9 minuta, zavisno od politike i broja ponavljanja. Za poređenje faza zadržati detaljno merenje.
3. Statistička kampanja je odvojena. Porediti običan MC na jednoj niti i na izabranom p, ostale dve metode na istom p, pa adaptivne pilote 20 i 40 sa istom ε. `adaptive_mc` već radi sve tri metode. Jedna finalna serija sa pet replikacija i fiksnim N = 280 zahteva najviše 8400 poziva bez dodatne matched kontrole. Pri 0,09–0,15 s po pozivu na više niti to je grubo 13–21 minut po seriji. Na jednoj niti gornji broj poziva uz 0,64 s po pozivu iznosi oko 90 minuta. Za referencu na jednoj niti prvo je racionalno izmeriti običan MC preko `profile_hpc` pa odvojeno planirati nezavisne replikacije. Cena više ε i više pilota se uvećava po seriji.
4. Primer budućeg poziva je `./POKRENI_ADAPTIVNO_UZORKOVANJE.ps1 -Mode final -PilotN 20 -Epsilon 30 -Threads 16 -MasterSeed 3801 -IO export`. Za drugi pilot promeniti `-PilotN 40 -MasterSeed 3802`. Alat `py -3 tools/compare_hpc_sampling.py putanja1 putanja2 --seconds 25 --tolerance 0.05 --output poredjenje.csv` koristi zadato vreme samo za označavanje uporedivih serija. Broj od 25 s je primer. Izabrati opseg na osnovu odvojene kalibracije i zadržati sve promašaje.

Nisu menjani generator slučajnih ulaza, statističke definicije, algoritam adaptivnog odlučivanja ili optimizator. Nema rezultata kompletne finalne kampanje. Za naredni korak najvrednije je proveriti stabilnost razlike 16 i 22 niti i izdvojiti cenu jedne mreže pri višestrukoj upotrebi u dužim serijama.
