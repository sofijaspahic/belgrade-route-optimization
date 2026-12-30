# Pametni Beograd: Simulacija urbanog saobraćaja i optimizacija turističkih ruta primenom HPC tehnologija

**FineTech** · Nina Kaljević, Sofija Spahić i Milica Tadić

Beograd, 28. decembar 2026.

## Sažetak

Koliko košta izbor redosleda obilaska kada se vreme putovanja menja od scenarija do scenarija? Na uličnoj mreži Beograda povezali smo simulaciju kretanja, Monte Karlo procenu i pretragu permutacija sa fiksnim krajevima. Merili smo tri vrste troška — vreme izvršavanja, broj simulacija potreban za zadatu preciznost i broj ocenjenih redosleda. U kampanji **extended** ceo ogled sa 280 scenarija bio je 6,42 puta brži na 20 niti nego na jednoj. Pri istom broju poziva antitetički parovi smanjili su empirijsku varijansu procene sredine za 79,37%, ali su povećali varijansu procene CVaR95 za 6,94%. Za pet međustanica 2-opt i potpuna pretraga izabrali su isti redosled uz 37 odnosno 120 evaluacija. Na izdvojenim matricama očekivano trajanje smanjeno je za 38,02%. U zasebnoj simulaciji tri kandidata na 20 novih uparenih scenarija ušteda je iznosila 63,31 min (38,35%). Merili smo kretanje i čekanje bez vremena provedenog u posetama. Zaključci se odnose na simulirani model sa sintetičkom potražnjom.

## 1. Uvod i istraživačka pitanja

Najkraći put na karti ne određuje vreme dolaska. Dve grupe na istom itineraru mogu stići na različite faze semafora, zateći različite gustine pešaka ili hodati različitim brzinama. Ako za svaki mogući redosled ponovimo celu simulaciju u mnogo uslova, trošak brzo raste. Zato prvo gradimo matrice po scenariju, zatim pretražujemo redoslede i na kraju najvažnije kandidate proveravamo u simulatoru.

1. Kako se sa obimom posla menja dobit od paralelizacije simulacija i koliko od nje ostaje kada merimo ceo ogled?
2. Koji dizajn uzorka daje precizniju procenu za isti budžet i menja li se odgovor kada umesto sredine posmatramo kašnjenje ili rep raspodele?
3. Koliko pouzdano pilot određuje broj poziva potreban za zadatu širinu intervala?
4. Koliko evaluacija može uštedeti lokalna pretraga i da li se prednost izabranog redosleda zadržava kada turisti zaista pređu rutu u simulatoru?

## 2. Simulacioni model

### 2.1. Grad i kretanje

Lokalni izvod [OpenStreetMap-a](https://www.openstreetmap.org/copyright) pretvaramo u usmereni graf. Čvorovi predstavljaju tačke mreže, a grane prohodne deonice sa dužinom i pravilima pristupa prema načinu kretanja. Ograničenja smera i prelazi mogu dati različita vremena za dva smera iste veze. Katalog povezuje znamenitosti sa mrežom. Izbor izvoda i priprema ulaza opisani su u [uputstvu za podatke](PODACI.md).

U [gradskom modelu](../src/belgrade/belgrade_sim.cpp) pešaci, turisti, biciklisti i automobili dele prostor i vreme. Signalni plan ograničava ulazak u raskrsnicu. Veća gustina na deonici može smanjiti brzinu pešaka. Na lokalnom nivou [modul kretanja](../src/sim/crowd.cpp) prostornim heširanjem ograničava traženje suseda na okolne ćelije. Postupak po principu [ORCA](https://gamma-web.iacs.umd.edu/ORCA/) traži brzinu blisku željenoj uz ograničenja koja učesnici dele pri izbegavanju sudara. Posebne provere sa RVO2 opisane su u [prilogu o simulatoru](izvestaj_simulatora.md). One ispituju lokalno kretanje i ne utvrđuju tačnost vremena turističkih tura u stvarnom gradu.

### 2.2. Ishod jedne simulacije

Za fiksnu pešačku turu šest turista kreće sa Trga republike, prolazi kroz Skadarliju, Tašmajdan i Muzej Nikole Tesle i završava na Slaviji. U [osnovnoj konfiguraciji](../configs/hpc/hpc_profile_smoke.yaml) korak je 0,5 s, horizont 7.200 s, a osnovna poseta traje 60 s. Poseta menja trenutak polaska na sledeću deonicu. Njeno trajanje oduzimamo iz posmatranog vremena. Ishod X je prosek vremena kretanja i čekanja šest turista u jednom scenariju. Oni dele uslove, pa šest zapisa ne daje šest nezavisnih scenarija. Završetak se proverava pre analize da nepotpuna tura ne bi prividno skratila prosek.

## 3. Monte Karlo metode

[Generator](../src/hpc/scenario_generator.cpp) preslikava devet uniformnih koordinata u parametre scenarija. Poseban tok slučajnih brojeva određuje realizaciju unutar simulatora.

| Koordinate od 0 | Parametri | Raspodela faktora |
|---|---|---|
| 0 | Zajednički nivo potražnje | 0,65, 1 ili 1,6 sa verovatnoćama 0,25, 0,50 i 0,25 |
| 1–3 | Stope dolazaka pešaka, automobila i biciklista | Odsečena lognormalna na [0,5, 2], koeficijenti varijacije pre odsecanja 0,20, 0,15 i 0,15 |
| 4–7 | Brzine pešaka, turista, automobila i biciklista | Odsečena lognormalna na [0,85, 1,15], koeficijent 0,05 |
| 8 | Trajanje posete | Odsečena lognormalna na [0,5, 2], koeficijent 0,30 |

Za koeficijent c parametri logaritma su σ² = ln(1 + c²) i μ = −σ²/2. Uniformna vrednost se preslikava na interval verovatnoća između granica, pa se primenjuje inverzna funkcija raspodele. Očekivanje faktora pre odsecanja je jedan. Zajednički nivo potražnje povezuje tri stope dolazaka.

**Običan MC** koristi samostalna izvlačenja. **Antitetički MC** uparuje U i 1 − U kroz svih devet koordinata, uz različite interne seedove. Za par X i X′ važi Var((X + X′)/2) = (Var(X) + Var(X′) + 2 Cov(X,X′))/4. Negativna kovarijansa pomaže sredini. Znak i jačina efekta nakon prelaska na indikator ili kvantil ne slede iz ove formule.

**Stratifikacija** deli prvu koordinatu na intervale sa granicama 0, 0,25, 0,75 i 1. Unutar stratuma h sa verovatnoćom Wₕ posmatranje dobija težinu Wₕ/nₕ. Pri N = 280 proporcionalna raspodela daje 70, 140 i 70 poziva. Ostale koordinate zadržavaju svoje transformacije. Metode se porede odvojeno prema principima [redukcije varijanse](https://artowen.su.domains/mc/Ch-var-basic.pdf).

**Adaptivni postupak** procenjuje potrebnu veličinu uzorka na pilotu, zatim generiše nezavisan glavni uzorak. Ako se varijansa sredine ponaša kao V/N, početni zahtev je zaokružena naviše vrednost (1,96/ε)² V̂, uz ograničenja broja parova ili jedinica po stratumu. Minimalni glavni uzorak ima 20 poziva, a pilot i glavni uzorak zajedno najviše 280. Pilot plaćamo u vremenu i broju poziva. Samu sredinu i ostvarenu poluširinu računamo samo iz glavnog uzorka. [Tačno pravilo izbora i zaokruživanja](../src/hpc/adaptive_sampling.cpp) zavisi od metode.

## 4. Statistička procena i rizik

Neka su težine wᵢ nenegativne i zbir im je jedan. Sredina je μ̂ = Σ wᵢXᵢ. Razlikujemo sledeće veličine.

| Mera | Računanje i tumačenje |
|---|---|
| Varijansa trajanja | Σ wᵢ(Xᵢ − μ̂)² opisuje rasipanje ishoda scenarija u s². |
| Procena varijanse sredine u replikaciji | Za običan MC delimo uzoračku varijansu s² sa N. Za parove delimo uzoračku varijansu proseka parova brojem parova. Za stratifikaciju koristimo Σ Wₕ²sₕ²/nₕ. |
| Standardna greška (SE) | Koren procenjene varijanse sredine, u s. Približan 95% interval je μ̂ ± 1,96 SE. |
| Empirijska varijansa procene | Za R nezavisnih replikacija i statistiku θ računamo V̂ = Σ(θ̂ᵣ − prosek procena)²/(R − 1). Smanjenje prema običnom MC je 100(1 − V̂ metode / V̂ običnog MC)%. |
| RMSE prema referenci | Koren prosečnog kvadrata razlike procenjene sredine i nezavisne simulirane reference. Uključuje i neizvesnost reference. |
| Relativna efikasnost (RE) | Odnos proizvoda V̂ i prosečnog vremena običnog MC prema istom proizvodu metode. Veće od jedan je povoljnije. |

Verovatnoća kašnjenja je Σ wᵢ I(Xᵢ > D). Posebno računamo udeo turista koji kasne. VaR95 je najmanja vrednost do koje je akumulirano bar 95% mase. Za CVaR95 sabiramo ponderisana trajanja od najdužeg dok ne iscrpimo gornjih 5% mase i delimo sa 0,05. Ako je potrebno uzimamo deo mase graničnog opažanja. Tako i kod jednakih trajanja rep ima tačno zadatu masu. Videti [Rockafellar i Uryasev](https://sites.math.washington.edu/~rtr/papers/rtr179-CVaR1.pdf) i [implementaciju](../src/hpc/risk_metrics.cpp). Za N = 280 sa jednakim težinama rep sadrži samo 14 ishoda. Varijabilnost procene repa zato merimo između replikacija.

## 5. Optimizacija turističkih ruta

Za početak a, kraj b i m obaveznih stanica tražimo permutaciju π. U scenariju i sabiramo svih m + 1 deonica redosleda (a, π, b) iz **iste** matrice Mᵢ. Zajednički uslovi povezuju vremena deonica. Varijansa zbira sadrži i dvostruki zbir kovarijansi parova deonica. Sabiranje pojedinačnih kvantila takođe ne daje, u opštem slučaju, kvantil ture.

Minimizujemo J(π) = E[T(π)] + λ ρ(T(π)), gde je ρ standardna devijacija ili CVaR95. Za λ = 0 odlučuje sredina. CVaR95 je trajanje u repu, pa dodatak uključuje i nivo samog trajanja. Ispitane vrednosti λ su 0, 0,5, 1 i 2.

[Potpuna pretraga](../src/hpc/tsp.cpp) ocenjuje m! redosleda. Najbliži sused pohlepno dopunjava putanju poređenjem kandidata, uz O(m²) ocena. [2-opt](https://doi.org/10.1287/opre.6.6.791) kreće od tog rešenja i ispituje obrtanje uzastopnih podnizova. Jedan pun prolaz ima O(m²) kandidata, a broj prolaza zavisi od instance. Ponovo ocenjujemo izmenjeni redosled jer je graf usmeren. Jedna puna ocena zahteva O(Nm) za sabiranje, a sortiranje za CVaR dodatnih O(N log N). Broj evaluacija zato nije isto što i proteklo vreme. [Optimizator](../src/hpc/optimizer.cpp) bira na treningu. Zamrznute redoslede vrednujemo na drugim matricama, a tri kandidata dodatno simuliramo.

## 6. HPC implementacija

[OpenMP](https://www.openmp.org/wp-content/uploads/openmp-4.5.pdf) paralelizuje petlju po scenarijima. Niti dele učitanu, nepromenljivu mrežu. Stanje agenata, generator i izlazna pozicija pripadaju scenariju. Seed zavisi od identiteta scenarija, a agregiranje ide po indeksu. Raspoređivanje zato može menjati vreme bez promene uzorka. Glavni režim je dynamic sa blokom 1. Statička raspodela je merena posebno.

Prethodna putanja ponovo je čitala izvezenu matricu. Optimizovana verzija prosleđuje je neposredno kroz memoriju uz zadržan CSV izvoz. Brojači gustine i popunjenosti ponovo koriste prostor između koraka, a proračuni putanja dele nepromenljivi zahtev umesto kopiranja mape kašnjenja. [Profilisanje i provere ekvivalentnosti](TASK3_IZVESTAJ.md) opisuju pojedinačne izmene.

Pri jakom skaliranju N je fiksno, S(p) = T(1)/T(p), a E(p) = S(p)/p. Ideal je S(p) = p. Ako deo f vremena mora ostati serijski, čak i bez drugih troškova ubrzanje je najviše 1/(f + (1 − f)/p) u tom modelu. Slabo skaliranje drži N/p = 4 i poredi T(4,1)/T(4p,p). Idealno bi vreme tada ostalo konstantno.

## 7. Eksperimentalna metodologija

### 7.1. Okruženje i granice merenja

Radili smo na procesoru Intel Core Ultra 9 185H sa 16 fizičkih jezgara i 22 logička procesora, uz 31,46 GiB RAM, Windows 11 (26300), mrežno napajanje i plan Balanced. Korišćeni su GCC 15.2.0, C++17, Release sa `-O3 -DNDEBUG`, OpenMP 4.5, Ninja i Python 3.14.0. Grafički prikaz je isključen. [Plan kampanja](../configs/hpc/final_campaign.json) određuje veličine i ponavljanja, a [pokretač](../tools/final_campaign.py) iz YAML šablona pravi pojedinačne konfiguracije.

| Poređenje | Šta je vremenski obuhvaćeno | Referenca i ponavljanja |
|---|---|---|
| A, B i C, MC blok | Priprema i provera bloka, izvršavanje simulacija i matrice, uključujući njihov prenos prema režimu | Medijana tri merenja po tački. A poredi optimizovani običan MC sa jednom niti za isti N. B održava četiri scenarija po niti. C menja implementaciju za isti N i p. |
| A, B i C, ceo ogled | Učitavanje mreže, generisanje, blok, agregacija, statistika, optimizacija i izvoz rezultata | Ista pravila. Izvan su start procesa, čitanje konfiguracije, kontrolni zbir i završna dijagnostika. |
| D, G i K, računski deo | Generisanje, simulacija sa matricama i statistika posmatranog uzorka. Kod adaptacije i pilot sa izborom budžeta. Bez učitavanja zajedničke mreže i izvoza izveštaja | Aritmetički proseci. D poredi metode na 22 niti. G poredi adaptivno sa fiksnim za istu metodu na 22 niti. K poredi različite režime, po pet replikacija. |

U A su korišćene 1, 2, 4, 8, 12, 16, 20 i 22 niti. U B su korišćene 1, 2, 4, 8, 16 i 22. Ponavljanje vremena na istim ulazima meri varijabilnost izvršavanja. Statističke replikacije zahtevaju različite tokove. Za D koristimo prefikse od 20, 50, 100, 200 i 280 poziva po metodi. Tačke iste krive dele ishode.

### 7.2. Poreklo i nezavisnost uzoraka

| Serija | Seedovi i dizajn |
|---|---|
| A–C | Osnovni master 12345, početni seed simulatora 1001. Kontrolni otisci proveravaju isti posao za uporedive konfiguracije. |
| D i F | D koristi master 41001. Nezavisna referenca F koristi 45003 i početni 3000001. Standard ima 1.000 referentnih poziva, extended 2.000. |
| G i K | Master 42001–42006 po profilu G. K koristi 43001–43005 za kontrole i ostvarene budžete iz profila 20/30. |
| H, I i J | H koristi 45001 i početni 1000001, J koristi 45002 i 2000001. I ispituje redoslede na treningu. Za svaku pretragu ima pet merenja vremena. |
| Puni simulator | [Zaseban protokol](../configs/hpc/task5_routes.yaml) koristi 55001 i seedove 5100001–5100020 uparene po redosledu. Horizont je 18.000 s. |

Standard ima [40.705 poziva u 108 koraka](../results/figures/task4/checks.json). Extended je 28.12.2026. od 00:11:57 do 02:08:03 po lokalnom vremenu izvršio [69.668 poziva u 134 koraka](../results/figures/extended/checks.json) bez nezavršenih tura. To je oko 1 h 56 min. Planirani plafon od 87.896 poziva uključuje maksimalne adaptivne budžete. Smoke i minimal služili su preliminarnoj proveri.

**Za glavno poređenje koristimo 20 replikacija.** Svih 8.400 standardnih zapisa D za tri metode ponavlja se u prvih deset od 20 replikacija extended. Provereni su identifikatori, seedovi, ulazne koordinate i ishodi. Ponovljeno je prvih 1.000 referentnih scenarija F, uz promenjenu težinu zbog veličine uzorka. Četiri zajednička profila G imaju iste jedinice. U obe kampanje kontrolni otisci H i J su redom `9755253004972820230` i `17130962060680944169`. Poklapa se svih 2.240 zapisa raspodela ruta. J jeste nezavisan od H. Njegovo ponavljanje u drugoj kampanji ne daje još jedan nezavisan skup. Broj poziva po sesiji iskazuje stvarni rad računara.

## 8. Rezultati

### 8.1. Skaliranje i optimizacija implementacije

[Medijane extended](../results/figures/extended/scaling.csv) i [standard](../results/figures/task4/scaling.csv) upoređene su pri istom N sa optimizovanom verzijom na jednoj niti. Udeo mreže je [medijana pojedinačnih odnosa vremena učitavanja i ukupnog vremena](../results/figures/extended/network.csv) na naznačenih p niti.

| Kampanja | N | p | Blok, 1 → p (s) | S bloka | Ceo ogled, 1 → p (s) | S ogleda | Udeo mreže |
|---|---:|---:|---:|---:|---:|---:|---:|
| Standard | 28 | 22 | 17,41 → 2,17 | 8,03× | 19,92 → 4,86 | 4,10× | 54,63% |
| Standard | 112 | 22 | 60,42 → 8,54 | 7,07× | 63,06 → 11,27 | 5,59× | 23,26% |
| Extended | 28 | 22 | 14,61 → 2,07 | 7,05× | 16,94 → 4,42 | 3,83× | 52,82% |
| Extended | 112 | 22 | 55,59 → 8,62 | 6,45× | 58,00 → 11,10 | 5,22× | 23,53% |
| Extended | 280 | 20 | 151,61 → 21,55 | 7,03× | 154,07 → 23,99 | **6,42×** | 10,12% |
| Extended | 280 | 22 | 151,61 → 21,36 | **7,10×** | 154,07 → 24,00 | 6,42× | 11,20% |

![Jako skaliranje za 280 scenarija, sekunde i ubrzanje prema broju niti](../results/figures/extended/plots/strong_280_1.png)

*Slika 1. Običan MC, medijane i rasponi tri merenja. Najkraće ukupno vreme je 23,9896 s na 20 niti, prema 23,9981 s na 22. Razlika od oko 8 ms ne opravdava tvrdnju da je 20 niti pouzdano bolje. Efikasnost celog ogleda na 20 niti je 32,11%.*

U [slabom skaliranju](../results/figures/extended/plots/weak.png) vreme bloka raste od 1,92 s za četiri scenarija na jednoj niti do 6,01 s za 88 na 22 niti. Slaba efikasnost iznosi 31,94% za blok i 53,22% za ceo ogled. Protok bloka raste, ali se vreme ne održava konstantnim.

U [seriji C](../results/figures/extended/plots/ablation.png), N = 28 i p = 22, polazna implementacija traje 2,337 s u bloku i 4,575 s ukupno. Optimizovana traje 2,072 i 4,422 s. Ušteda je 11,36% i 3,34%. Samo direktan prenos dao je sporiji blok (2,352 s), samo memorijske izmene najkraći (2,027 s), a sve izmene uz static 2,291 s. Kombinovanje izmena ne garantuje zbir pojedinačnih dobitaka.

U [kontrolama K](../results/figures/extended/combined.csv) običan MC sa istim ulazima koristi redom 88, 50, 98, 40 i 48 poziva, prosečno 64,8. Polazni serijski kod traje prosečno 40,75 s, optimizovani serijski 34,34 s, a optimizovani na 22 niti 4,11 s. Odnos prvog i trećeg proseka iznosi **9,91×** prema [8,90× u standard](../results/figures/task4/combined.csv) za isti dizajn. Ovo je kombinovani doprinos implementacije i paralelizacije u računskom delu. Za procenu vremena celog ogleda koristimo seriju A.

### 8.2. Preciznost i rizik

Pri N = 280 i 22 niti dobijeni su sledeći [proseci iz 20 replikacija](../results/figures/extended/efficiency.csv). Empirijska varijansa odnosi se na procenu sredine.

| Metoda | Vreme (s) | Prosek SE (s) | Varijansa (s²) | RMSE (s) | RE |
|---|---:|---:|---:|---:|---:|
| Obična | 22,12 | 10,23 | 148,72 | 14,06 | 1,00 |
| Antitetička | 21,72 | 6,02 | 30,68 | 7,61 | 4,94 |
| Stratifikovana | 21,90 | 10,36 | 149,59 | 13,09 | 1,00 |

[Referentni uzorak](../results/figures/extended/reference.csv) daje sredinu 3.062,23 s sa SE 3,89 s i približnim 95% intervalom od 3.054,62 do 3.069,85 s. Rok od 3.000 s prekoračen je u 61,70% scenarija. Pojedinačni turisti kasne u 56,84% slučajeva. VaR95 je 3.370,26 s, a CVaR95 je 3.452,74 s. Razlika između RMSE i korena empirijske varijanse zavisi i od odstupanja proseka replikacija od ove procenjene reference.

| Smanjenje varijanse prema običnom MC | Standard, parovi | Extended, parovi | Standard, stratifikacija | Extended, stratifikacija |
|---|---:|---:|---:|---:|
| Sredina | 76,21% | **79,37%** | 13,76% | −0,58% |
| Verovatnoća kašnjenja | 49,54% | **18,27%** | −25,02% | −33,29% |
| CVaR95 | 11,46% | −6,94% | 30,53% | **18,05%** |

![Promena varijanse za tri statistike u odnosu na običan Monte Karlo](../results/figures/extended/plots/variance_reduction.png)

*Slika 2. [Proračun po statistici](../results/figures/extended/variance.csv) pri 280 poziva po metodi. Negativan procenat znači veću varijansu. Pri proširenju uzorka stratifikacija za sredinu i antitetička metoda za CVaR95 prelaze sa pozitivne na negativnu stranu.*

### 8.3. Adaptivni budžet

Za cilj ε = 20 s, pet replikacija i 22 niti, antitetički pilot od 40 poziva dao je pet pogodaka. Izvršeno je prosečno 40 + 105,6 = **145,6 poziva**. Pilot je trajao 2,78 s, glavni deo 7,26 s. Prema fiksnih 280 poziva iste metode (18,92 s), ukupnih 10,04 s znači **46,96% manje vremena** i 48% manje poziva. Prosečna poluširina bila je 18,23 s prema 11,15 s za fiksni uzorak. Oba postupka su dostigla cilj u 5/5 slučajeva, uz različitu ostvarenu preciznost.

![Budžeti sa pilotom i ušteda vremena sa brojem pogodaka cilja](../results/figures/extended/plots/adaptive_tradeoff.png)

*Slika 3. Šest kombinacija pilota i cilja, po pet ponavljanja na 22 niti. Za ε = 20 s pilot od 20 poziva uz parove daje 3/5 pogodaka. Pri pilotu 40 obična i stratifikovana metoda imaju po 0/5. Vreme uz promašaj nije ušteda pri zadatoj preciznosti.*

Za pilot 40 i ε = 30 s parovi daju samo 2/5 pogodaka, iako je tolerancija veća. Profili koriste zasebne tokove i prilagođavaju N cilju. [Svih 18 kombinacija](../results/figures/extended/adaptive.csv) uključuje promašaje i slučajeve ograničene budžetom.

### 8.4. Redosled obilaska

Za tri međustanice početni redosled već minimizuje ispitani cilj na treningu. Za pet međustanica i CVaR95 sa λ = 1 dobijamo sledeću [ocenu na izdvojenih 280 matrica](../results/figures/extended/route_scores.csv). Evaluacije su prebrojane na treningu od 280 drugih matrica.

| Algoritam | Evaluacije | Sredina (s) | CVaR95 (s) |
|---|---:|---:|---:|
| Početni redosled | 1 | 9.684,51 | 10.650,67 |
| Najbliži sused | 16 | 8.922,96 | 9.806,73 |
| 2-opt | 37 | 6.002,13 | 6.600,95 |
| Potpuna pretraga | 120 | 6.002,13 | 6.600,95 |

**Trg republike → Kalemegdan → Skadarlija → Tašmajdan → Muzej Nikole Tesle → Hram Svetog Save → Slavija** je zajednički izbor poslednja dva postupka. Procenjeno skraćenje prema početnoj ruti je 38,02%. Sa inicijalizacijom najbližim susedom 2-opt koristi 1 − 37/120 = 69,17% manje evaluacija. Za sve ispitane vrednosti λ optimum ostaje isti uz obe mere rizika. Kod duge ture sve četiri rute prelaze rok od 3.000 s u svim validacionim scenarijima. Taj prag ne razdvaja kandidate.

### 8.5. Direktna validacija

Za svaki od tri različita redosleda koristili smo istih 20 novih scenarija. Ostvareno je 3 × 20 × 6 = **360 od 360 obilazaka**. Za ovu dužu turu unapred je postavljen rok od 9.600 s za grupni prosek. [Direktna merenja](../results/figures/task5/summary.csv) odnose se na kretanje i čekanje.

| Redosled | Prosek (min) | SD scenarijskih proseka (min) | Udeo grupa iznad 160 min |
|---|---:|---:|---:|
| Početni | 165,06 | 10,31 | 60% |
| Najbliži sused | 152,12 | 9,32 | 25% |
| Izabrani | 101,75 | 6,22 | 0% |

Prosek [uparenih razlika](../results/figures/task5/paired.csv) daje uštedu od **63,31 min odnosno 38,35%**. SE razlike iznosi 56,50 s za 20 parova. Nula zabeleženih kašnjenja na izabranoj ruti ne isključuje buduće kašnjenje. U punom simulatoru upoređena su samo tri redosleda.

## 9. Diskusija

**Veličina problema i paralelizacija.** Pri 22 niti udeo učitavanja mreže pada sa 52,82% za 28 scenarija na 11,20% za 280. Veći posao raspodeljuje početni trošak na više scenarija. Zato ukupno ubrzanje raste čak i kada je ubrzanje samog bloka slično. Pri N = 28 u extended je blok na 22 niti završio nešto ranije nego u standard, ali je vreme na jednoj niti palo još više. Odnos je zato manji. Pri N = 112 i kraće serijsko i duže paralelno vreme smanjuju odnos. Moguća objašnjenja uključuju raspoređivanje posla, deljenje hardverskih resursa i trenutno opterećenje. Uz tri ponavljanja i bez kontrolisanog merenja frekvencije i temperature ne možemo izdvojiti njihov pojedinačni doprinos.

**Izbor statistike.** Par brzog i sporog hoda može dati stabilniji prosek, dok oba člana para mogu ostati na istoj strani praga kašnjenja. To je moguće objašnjenje različitih dobitaka. Doprinos pojedinačnih koordinata nije izolovan. Stratifikacija kontroliše zastupljenost nivoa potražnje. Unutar nivoa ostaje varijabilnost brzina, čekanja i putanja. Ako se proseci nivoa malo razlikuju, korist za ukupnu sredinu može biti mala čak i kada nivoi različito doprinose ekstremima. Rezultat za CVaR95 opravdava takvu hipotezu, ali je ne dokazuje. Promena znaka dve procene pri prelasku sa 10 na 20 replikacija pokazuje koliko je rangiranje osetljivo na mali uzorak.

**Pilot.** Potcenjena varijansa vodi premalom glavnom uzorku. Veći pilot može stabilizovati procenu uz dodatni trošak. U profilu 40/20 taj trošak se isplatio za antitetičke parove u svih pet provera cilja. Broj pogodaka meri ostvarenu poluširinu, a ne pokrivenost nepoznate sredine intervalom. Pet ponavljanja nije dovoljno za opštu garanciju.

**Od matrice do obilaska.** 2-opt je uklonio dovoljno nepovoljnih deonica da se u ovoj instanci izjednači sa iscrpnim izborom. Druga početna tačka pretrage ili skup stanica mogu voditi lokalnom minimumu. Stabilan izbor pri promeni λ znači da testirani kriterijumi među dostupnim rutama nisu izdvojili drugačiji kompromis. Za druge pragove ili skupove stanica to ostaje otvoreno.

Matrično i direktno poređenje daju isti poredak tri kandidata. Relativne uštede se razlikuju za oko 0,33 procentna poena. Te procene potiču iz različitih skupova. Za preciznije ispitivanje aproksimacije uporedili smo direktna vremena sa odgovarajućim procenama na matricama istih 20 scenarija. Puni simulator je u proseku dao 56,54 s više za početnu rutu, 122,21 s više za najbližeg suseda i 53,97 s više za izabranu rutu. Saglasnost odluke može, dakle, postojati uz odstupanja pojedinačnih procena vremena.

## 10. Ograničenja

- Potražnja i brzine su sintetičke. Realna mreža bez terenske kalibracije ne daje pouzdanu prognozu stvarnog vremena dolaska.
- Vremena su izmerena na jednom računaru. Broj logičkih procesora nije broj jednakih fizičkih jezgara.
- Dvadeset replikacija daje ograničenu preciznost procene varijanse, posebno u repu. Velika simulirana referenca takođe ima grešku.
- Matrice aproksimiraju uslove na deonicama. Puni simulator proverava samo tri redosleda na jednom skupu od pet međustanica. Rezultati se ne mogu preneti na proizvoljan grad ili broj stanica.
- Različite mere dobitka imaju različite imenioce. Množenje ubrzanja programa, smanjenja varijanse i smanjenja broja evaluacija ne bi predstavljalo izmerenu korist sistema.

## 11. Zaključak

1. Za najveći ispitani problem paralelizacija je skratila vreme celog ogleda sa 154,07 na 23,99 s. Dobit ograničavaju i faze izvan paralelnog bloka.
2. Za procenu sredine i verovatnoće kašnjenja najbolje rezultate u glavnom poređenju dali su antitetički parovi. Za CVaR95 najnižu empirijsku varijansu imala je stratifikacija.
3. Pilot od 40 poziva za cilj 20 s uz parove dao je 5/5 pogodaka uz 46,96% manje vremena. Druge konfiguracije pokazuju zašto je uz vreme potrebno objaviti i broj promašaja.
4. 2-opt je koristio 83 evaluacije manje od potpune pretrage uz isti izbor. Prednost redosleda potvrđena je u direktnom poređenju sa dva druga kandidata.

Računarski trošak odlučivanja pod neizvesnošću možemo smanjiti na tri odvojena mesta. Paralelno izvršavanje skraćuje čekanje na simulacije, dizajn uzorka određuje koliko pouzdano procenjujemo izabranu statistiku, a pretraga ograničava broj redosleda koje ocenjujemo. Direktna provera pokazuje koliko se tako dobijena odluka održava u detaljnijem modelu.

## 12. Doprinosi članica tima

- **Nina Kaljević** razvila je simulacioni model u istraživačkom toku, generator scenarija, osnovni Monte Karlo i početnu OpenMP paralelizaciju.
- **Sofija Spahić** razvila je formulaciju izbora redosleda, potpunu pretragu, najbližeg suseda, 2-opt i evaluaciju pretraga.
- **Milica Tadić** radila je na naprednom uzorkovanju, proceni rizika, memorijskim optimizacijama i prenosu matrica, profilisanju, integraciji i eksperimentalnoj evaluaciji.
- **Zajednički rad** obuhvata osnovu simulatora, scenario Beograda, usaglašavanje ulaza i izlaza i povezivanje tri istraživačka dela. Poreklo zasebno dostavljenog prikaza opisano je u [tehničkom prilogu](TASK7_IZVESTAJ.md).

## 13. Literatura i prilozi

1. OpenStreetMap contributors. [Podaci, autorstvo i ODbL](https://www.openstreetmap.org/copyright). Ulična i pešačka mreža.
2. J. van den Berg i saradnici. [Optimal Reciprocal Collision Avoidance](https://gamma-web.iacs.umd.edu/ORCA/). Princip lokalnog izbegavanja sudara.
3. A. B. Owen. [Variance Reduction, poglavlje 8](https://artowen.su.domains/mc/Ch-var-basic.pdf). Antitetičko i stratifikovano uzorkovanje.
4. R. T. Rockafellar i S. Uryasev. [Optimization of Conditional Value-at-Risk](https://sites.math.washington.edu/~rtr/papers/rtr179-CVaR1.pdf). Rizik u gornjem repu raspodele.
5. G. A. Croes (1958). [A Method for Solving Traveling-Salesman Problems](https://doi.org/10.1287/opre.6.6.791). Lokalno poboljšanje redosleda.
6. OpenMP Architecture Review Board. [OpenMP Application Programming Interface 4.5](https://www.openmp.org/wp-content/uploads/openmp-4.5.pdf). Organizacija paralelnog izvršavanja.

**Eksperimentalni prilozi** · [Extended, tabele i slike](../results/figures/extended/) · [Standard](TASK4_IZVESTAJ.md) · [Direktna validacija](TASK5_IZVESTAJ.md) · [Evidencija](../results/eksperimenti.md)

**Tehnički prilozi** · [Simulator](izvestaj_simulatora.md) · [Metode i prethodne faze](ISTRAZIVANJE.md) · [Stratifikacija](TASK1_IZVESTAJ.md) · [Adaptacija](TASK2_IZVESTAJ.md) · [Profilisanje](TASK3_IZVESTAJ.md) · [Demonstracija](DEMO.md)
