# Task 5 | Završna integracija i validacija FineTech

> Tehnički prilog iz prethodne faze. [Završni izveštaj](izvestaj.md) koristi extended za HPC i uzorkovanje, a direktnu proveru ruta obrađuje zasebno.

**Ishod.** Na lokalnoj grani `integration/final-release` od `a99c17d` završen je čist Release build sa 20/20 CTest testova. Na 20 novih zajedničkih scenarija prednost izabranog redosleda u punom simulatoru iznosi 38,35%. Prethodni rezultat na 280 nezavisnih matrica ostaje 38,02%. Nema poznate kritične greške u proverenom toku. [Zajednički izveštaj](ISTRAZIVANJE.md) · [Evidencija izvršavanja](../results/eksperimenti.md)

## Pregled koda i razgraničenje metoda

- Pregledani su struktura repozitorijuma, konfiguracije, CMake i PowerShell pokretači, generator i raspoređivanje, simulacija, izvoz matrica, statistika, optimizacija i provere Taska 4. Posebno su proverene granice između programa `run_monte_carlo`, `compare_mc`, `adaptive_mc`, `profile_hpc` i `optimize_route`.
- Aktivni generator u `src/hpc/scenario_generator.*` ima devet koordinata. Stari sedmodimenzionalni model u `src/hpc/reference/` ostaje za istorijsku reprodukciju. U 280 fajlova scenarios.csv provereno je svih 40.705 redova standardne kampanje, svaki sa devet koordinata u [0,1]. Novi seedovi za Task 5 ne preklapaju se sa tim ulaznim i internim seedovima.
- Simulator prima stope po minutu, brzine u m/s i trajanja u sekundama. Tri režima prenosa matrica razlikuju se po čitanju i pisanju. Usmerene deonice se identifikuju po imenima, a vreme po koloni estimated_s. Nedostupni parovi sa found=0 ne daju besplatnu deonicu. Deonice se sabiraju unutar istog scenarija pre računanja rizika. U ponderisanim pozivima optimizator i provera rute dobijaju isti vektor težina.
- Za opis rizika varijansa koristi normalizovane mase, odnosno deljenje sa N za jednake težine. SD je njen koren. Za procenu greške sredine koriste se uzoračke varijanse nezavisnih jedinica sa korekcijom za jedan stepen slobode. Zato se uzoračka SD iz konzole demonstracije može razlikovati od SD optimizatora. Opisni interpolirani p95 i Studentov interval iz statistics.cpp imaju drugačiju svrhu od ponderisanog VaR95 i normalnog intervala u D/G.
- Kašnjenje je strogo prekoračenje roka. VaR95 je prvi prag sa kumulativnom masom najmanje 0,95. CVaR95 uzima najviših 5% mase, sa delom graničnog ishoda kada je potrebno. Oba cilja, sredina + λ SD i sredina + λ CVaR95, zadržana su. Kod oba je λ = 0 provera optimuma sredine.
- Pre OpenMP regiona pripremaju se ulazi sa zasebnim internim seedovima. Mreža je zajednička za čitanje, svaki scenario ima privatno stanje, određeni indeks rezultata i jedinstveno ime matrice. Izuzeci se čuvaju po indeksu. Redukcija prati redosled scenarija. Za jednu nit koristi se sekvencijalna petlja. Unutrašnja paralelizacija je ograničena, a stvarni broj niti proverava se u runneru. Pregled i testovi nisu pokazali trku podataka. Dinamički detektor trka nije korišćen.

## Dodatna provera u punom simulatoru

[Protokol](../results/eksperimenti.md#task-5--protokol-dodatne-provere-pre-merenja-27122026) i [YAML](../configs/hpc/task5_routes.yaml) definisani su pre merenja. Program `profile_hpc` izvršava zadatu turu bez novog izbora redosleda. Redosledi se čitaju samo iz trening redova [Taska 4](../results/figures/task4/route_scores.csv) za pet međustanica, CVaR95 i λ = 1. Potpuna pretraga i 2-opt vratili su istu permutaciju, pa je ona simulirana jednom po scenariju.

Običan MC sa 20 scenarija po redosledu, osam niti, dynamic 1, šest turista, početni ulaz 55001 i interni seedovi 5100001–5100020. Menja se samo lista međustanica. Provereni su ID-evi turista i podudarnost svih devet koordinata po paru. Horizont 18.000 s pokriva dužu turu, dolaske i posete. Rok 9.600 s odgovara približno sredini početne rute na treningu, pa je informativan za dugačku turu. Rok od 3.000 s u Tasku 4 nije menjan.

| Redosled | Završeno | Sredina u simulatoru (s) | Opisna SD (s) | Grupe preko roka | Turisti preko roka | Matrica (s) | Simulator − matrica (s) |
|---|---:|---:|---:|---:|---:|---:|---:|
| Početni | 120/120 (100%) | 9.903,90 | 618,34 | 12/20 (60%) | 54,17% | 9.847,36 | +56,54 |
| Potpuna pretraga i 2-opt | 120/120 (100%) | 6.105,29 | 373,31 | 0/20 (0%) | 0% | 6.051,32 | +53,97 |
| Najbliži sused | 120/120 (100%) | 9.127,34 | 559,22 | 5/20 (25%) | 29,17% | 9.005,14 | +122,21 |

[Agregati](../results/figures/task5/summary.csv) · [Uparena vremena](../results/figures/task5/paired.csv). Svaki redosled ocenjen je na istim matricama iz početne simulacije, uparenim po novom seedu. Kolona matrica zato se razlikuje od prethodne nezavisne serije J. Trajanje grupe je prosek kretanja i čekanja svih šest turista bez poseta. Izabrana ruta je prosečno kraća za 3.798,61 s uz SE uparene razlike od 56,50 s. Približno 63 minuta uštede odnosi se na ovu instancu i ovaj model. Matrice računaju putanje uz posmatrana kašnjenja. Simulirani turisti prate najkraće rastojanje uz individualne brzine. Razlika uključuje i te razlike u modelu.

Svih šest turista stiglo je na cilj u svih 60 izvršavanja. Skripta čuva broj započetih i završenih tura. Ako nedostaje makar jedan završetak, bezuslovna sredina, SD i kašnjenje odgovarajućeg redosleda ostaju prazni. Sa 20 scenarija CVaR95 zavisi od jednog najdužeg scenarija. Program ga upisuje u lokalnu statistiku, ali ga ne koristimo kao stabilnu procenu. Provera tri kandidata ne rešava svih 120 permutacija u punom simulatoru.

## Provera nalaza Taska 4 bez ponavljanja simulacija

Ponovljena agregacija iz ulaza sesije `session_20261227_170339_651128` u `final_standard_20261227_170339` potvrdila je 108 koraka, 40.705 poziva, 228 evidentiranih nezavisnih tokova i 0 nepotpunih scenarija. Sadržaj svih 12 objavljenih CSV tabela, uključujući plan, poklapa se sa izvornom sesijom i ponovo izračunatim agregatima. Proverena je čitljivost 21 PNG i odgovarajućeg SVG-a i pregledana logika izbora kolona. Postojeći grafikoni su sačuvani.

| Test | Potvrđeno iz izvora |
|---|---|
| [Skaliranje](../results/figures/task4/scaling.csv), tri vremena po tački | 22 naspram 1 niti za N = 28 i 112. Blok 8,03× i 7,07×, efikasnost 36,48% i 32,16%. Ceo ogled 4,10× i 5,59×. Pri N = 28 ukupna medijana na 16 niti je 4,875 s, a na 22 niti 4,855 s |
| Implementacija, N = 28 pri 22 niti | Blok 2,788 → 2,169 s (−22,20%), ceo ogled 5,384 → 4,855 s (−9,83%). Izolovana promena prenosa usporava blok za 3,87% |
| [Kombinovani doprinos](../results/figures/task4/combined.csv) | Od polazne serijske do optimizovane paralelne kontrole K1 dobijeno je 8,90× za računanje na istom budžetu po replikaciji. Merenje isključuje početno učitavanje mreže |
| [Statističko poređenje](../results/figures/task4/mc_replications.csv), 10 replikacija, N = 280 | Smanjenje varijanse za antitetičku i stratifikovanu metodu redom iznosi 76,21% i 13,76% za sredinu, 49,54% i −25,02% za procenu verovatnoće kašnjenja, 11,46% i 30,53% za CVaR95 |
| [Adaptacija](../results/figures/task4/adaptive.csv), pet replikacija | Za sve četiri serije provereni su pogoci i zbir trajanja pilota i glavne faze. Pri pilotu 20 i cilju 30 s antitetička štedi 75,90% vremena, uz samo 2/5 pogodaka. Obična štedi 21,65% uz 5/5 |
| [Optimizacija](../results/figures/task4/route_scores.csv) | Pet međustanica, 280 trening i 280 validacionih matrica. Sredina 9.684,51 → 6.002,13 s (−38,02%). Za CVaR95 i λ = 1 isti redosled uz 37 evaluacija sa 2-opt prema 120 iscrpno. Za obe veličine i oba kriterijuma λ iz skupa {0, 0,5, 1, 2} ne menja optimum. Sve duge rute prekoračuju izvorni rok |

Broj ponavljanja ograničava rangiranje metoda. [Izveštaj Taska 4](TASK4_IZVESTAJ.md) ostaje izvor za sva prethodna merenja.

## Tehničke izmene i provere

**Ninin simulator i Sofijini optimizacioni algoritmi nisu menjani.** Datoteke u src/, istorijski izlazi i slike iz Taska 4 ostali su netaknuti. Nisu uvedene nove zavisnosti. Nije pronađen razlog za izmenu matematičkih definicija.

| Fajlovi | Razlog i promena |
|---|---|
| configs/hpc/task5_routes.yaml, tools/validate_routes.py | Nova skripta učitava tri zamrznute rute, menja samo listu međustanica, proverava uparivanje i završavanje i koristi nov direktorijum |
| results/figures/task5/summary.csv i paired.csv | Odvojeni zbirni i upareni rezultati. Pojedinačni logovi, zapisi turista, YAML kopije i matrice ostaju lokalno u results/outputs/task5_20261227_234714_483035 |
| POKRENI_INTEGRACIJU.ps1, POKRENI_STRATIFIKACIJU.ps1, POKRENI_ADAPTIVNO_UZORKOVANJE.ps1 | Pokretači su ostavljali dodatke u PATH-u pozivajućeg PowerShell-a. Blok finally sada vraća prethodnu vrednost i radni direktorijum |
| START_WINDOWS.ps1 | Ranije je tražio Visual Studio i rezervnu lokaciju CMake-a samo na disku C. Koristi sistemski ProgramFiles |
| README.md, docs/INTEGRACIJA.md, docs/ISTRAZIVANJE.md | Zajednički tok, podaci, preduslovi i nalazi. Usklađeni su referentni uzorak F, granice merenja i različiti I/O režimi |
| docs/OPTIMIZACIJA.md, docs/MONTE_CARLO.md | Ispravljena tvrdnja da evaluate_route uvek ima drugi cilj i dopunjen opis raspoređivanja niti |
| docs/TASK1_IZVESTAJ.md, docs/TASK2_IZVESTAJ.md, docs/TASK3_IZVESTAJ.md, docs/izvestaj.md | Obeleženi istorijski preseci uz upućivanje na završne nalaze |
| docs/TASK5_IZVESTAJ.md, docs/dnevnik.md, results/eksperimenti.md | Zapis protokola, stvarno izvršenih provera, ograničenja i predloga PR-a |

### Šta je izvršeno u Tasku 5

- Čist Ninja Release u novom direktorijumu, Windows 11, GCC 15.2.0, OpenMP 4.5. Svih 77 koraka izgradnje je prošlo. CTest je završio 20/20 za 32,23 s, sa pravom mapom i podacima raskrsnice. Obuhvaćeni su osnovni testovi, raskrsnice, mape, MC, optimizator, referentni postupak, HPC profili, adaptivno i stratifikovano uzorkovanje, niti i integracija.
- Dva pokretanja POKRENI_INTEGRACIJU.ps1 iz nadređenog direktorijuma, pre i posle izmene pokretača. U oba je prošao CTest. Osam istih scenarija na 1 i 4 niti daje identical=1. Samostalni optimizator i ugrađena ocena podudaraju se za CVaR95 i λ = 1 (J = 6.235,536 s). Na kratkoj turi početna ruta je već izabrani optimum, po 24/24 završena obilaska na četiri nova scenarija. U oba izvršavanja sadržaji risk.csv, evaluation.csv i evaluation_risk.csv su jednaki.
- Smoke za stratifikaciju i adaptaciju na 4 niti i za profilisanje na 1 i 4 niti. HPC otisci za četiri scenarija su identični. Prva spoljna provera skripte za stratifikaciju prekinula je prikaz filtriranjem dela PowerShell tabele. Ponovljeno je sa celim prikazom. Sva tri pokretača su prošla. Proveren je povratak radnog direktorijuma i PATH-a.
- Finalni pokretač je izvršen samo u režimu plana za smoke, minimal, standard, extended i zasebno standard J. Provereni maksimumi su 508, 9.072, 54.976, 87.896 i 3.920 poziva. Kompletna kampanja nije ponovljena.
- Direktna validacija je proverena prema statistikama C++ programa za sva tri redosleda. Dodatne provere u memoriji potvrdile su odbijanje nepodudarnog seeda i praznu sredinu i kašnjenje kada jedan turista ne završi. Te kontrolne izmene nisu upisane u merene rezultate.
- PowerShell skripte su sintaksno proverene. Stari grafički i Visual Studio tokovi nisu pokretani. Izvršavanje je provereno za headless GCC/Ninja. Nisu testirani drugi računari. Testovi zavisni od mapa ovde su uključeni.
- Provereni su praćeni fajlovi i pravila .gitignore. Lokalni buildovi, Python keš, podaci, .env i results/outputs/ ostaju van commita. Nema praćenih lokalnih izvršnih fajlova, objekata ili velikih sirovih eksperimenata. Pretraga uobičajenih oznaka ključeva i tokena u projektu nije dala nalaz. Stari referentni programi ostaju zbog ponovljivosti prethodnih ogleda.

### Komande za proveru

Iz korena u PowerShell-u pripremiti [timske podatke](PODACI.md). CMake, Ninja, MinGW GCC sa OpenMP i Python treba da budu dostupni u PATH-u. U korišćenoj instalaciji CLion-a za MinGW i Ninja korišćeni su poddirektorijumi mingw/bin i ninja/win/x64 ispod CLion/bin. Izabrati nov build direktorijum za potpuno čist build. Paket RVO2 je uključen.

```powershell
cmake -S . -B build-task5-clean -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
cmake --build build-task5-clean --parallel 6
ctest --test-dir build-task5-clean --output-on-failure
.\POKRENI_INTEGRACIJU.ps1
python tools/validate_routes.py --build build-task5-clean
```

Za pomoćne skripte koristi se Python okruženje iz [requirements.txt](../requirements.txt). Direktna validacija koristi standardnu biblioteku i postojeći modul benchmark_hpc.

```powershell
.\POKRENI_STRATIFIKACIJU.ps1 -Mode smoke -Threads 4
.\POKRENI_ADAPTIVNO_UZORKOVANJE.ps1 -Mode smoke -Threads 4
.\POKRENI_HPC_PROFILISANJE.ps1 -Mode smoke -Threads 1,4 -Scenarios 4 -Repetitions 1 -Warmups 0
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode standard -Plan
```

## Stanje integracije i predlog PR-a

Grana za pregled je `integration/final-release`. Zajednički predak sa main je `81ed36d`. Rad Sofije na `sofija/optimizacija` (`c8fb1f4`) i Ninina grana `nina-monte-carlo` (`fcff471`) već su u istoriji `milica/integracija` (`a99c17d`). Na poslednjoj proveri vrh PR-a #1 bio je `c8fb1f4`, a PR-a #2 `a99c17d`. Staro lokalno ime sa kosom crtom ne treba pomešati s novom Nininom granom. Sadržaj starije grane milica/advanced-monte-carlo na 616b60d ima isto Git stablo kao ff5d377 u integrisanoj istoriji. Nema posebne razlike u tom snimku koju bi trebalo preuzeti.

Uloge su proverene prema istoriji, [beleškama o MC](MONTE_CARLO.md) i [dokumentaciji pretrage](OPTIMIZACIJA.md). Osnova simulatora je zajednički rad evidentiran i u ranijim commitima. Doprinosi istraživačkih modula navedeni su u [README](../README.md). Autorstvo je sačuvano. Nije izvršeno slanje grane, otvaranje PR-a, spajanje, brisanje grana niti prepisivanje istorije.

**Predloženi naslov PR-a** — FineTech — integracija simulacije, Monte Karlo procene i optimizacije sa direktnom validacijom ruta

**Predloženi opis**

> Grana objedinjuje generator sa devet koordinata, OpenMP, tri plana uzorkovanja, dvostepenu adaptaciju, statistiku rizika i tri pretrage. Zadržava rezultate standardne kampanje od 40.705 poziva. Na dodatnih 20 zajedničkih scenarija po redosledu svi turisti su završili obilazak, a izabrana tura je u proseku kraća 38,35% od početne.
>
> Čist GCC Release prošao je 20/20 CTest testova i integracionu probu sa 1 i 4 niti. Za reprodukciju pripremiti timski snimak podataka i pratiti komande iz README-a. Sintetička potražnja, mali uzorak za direktnu proveru i promašaji adaptivnog cilja ograničavaju generalizaciju. Pre spajanja proveriti da se porede poslednje verzije grana i sačuvati pojedinačne commitove.

**Spremnost.** Tehnički spremno za pregled. Pre objavljivanja potrebna je potvrda vlasnice zadatka. Za punu demonstraciju na drugom računaru preneti i lokalne podatke izvan Gita.

### Lokalna Git provera posle pripreme grane

Kopija je prvobitno bila plitka. Dopunjena je istorija i proverena povezanost objekata pomoću `git fsck --connectivity-only --no-dangling`. Stari lokalni filter za origin tražio je isključivo dve grane, uključujući odsutnu `nina/monte-carlo`, zbog čega je `git fetch --dry-run` prijavio da referenca ne postoji. U ovoj kopiji vraćen je standardni lokalni filter za sve grane pomoću `git remote set-branches origin "*"`. Ponovljeni probni fetch je prošao. Postavka se ne prenosi commitom. Nije izvršen prune ni push.
