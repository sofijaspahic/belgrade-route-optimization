# FineTech | Koliko brzo možemo da procenimo i izaberemo turističku rutu?

> Tehnički prilog iz prethodne faze. [Završni izveštaj](izvestaj.md) koristi extended za HPC i uzorkovanje, a direktnu proveru ruta obrađuje zasebno.

**Standardna kampanja, 27.12.2026.** Od 17:03:39 do 18:21:48 završeno je 108 koraka sa 40.705 poziva simulatora. Sve provere su prošle, bez nezavršenih tura. [Rezime provera](../results/figures/task4/checks.json) · [Plan](TASK4_PLAN.md) · [Tabele i grafikoni](../results/figures/task4/) · [Kratka provera](TASK4_SMOKE.md)

Na ovoj mreži i računaru paralelizacija je ubrzala ceo ogled do **5,59×**. Antitetičko uzorkovanje je za odabrani prag preciznosti bilo uspešno već na manjem testiranom budžetu. Za pet međustanica promena redosleda smanjila je prosečno procenjeno trajanje za **61,37 minuta** po validacionoj matrici. Promena težine rizika nije donela dodatno poboljšanje.

## Ključni rezultati

| Pitanje | Konfiguracija i ponavljanja | Izmereni rezultat | Granica zaključka |
|---|---|---|---|
| A · Koliko pomaže paralelizacija? | Običan MC, 1–22 niti, po 3 vremena za svaku od 8 tačaka | N = 28 daje 8,03× za blok i 4,10× ukupno. N = 112 daje 7,07× i 5,59×. Najniže medijane na 22 niti | Pri N = 28 ceo ogled je na 16 niti samo 0,02 s sporiji |
| B · Koliko raste protok? | 4 scenarija po niti, 1–22 niti, 3 vremena | Blok raste od 1,96 do 12,04 scenarija/s, slaba efikasnost na 22 niti 27,96% | Trošak po scenariju varira |
| C · Šta donosi implementacija? | N = 28, 22 niti, po 3 vremena | Blok kraći 22,20%, ceo ogled 9,83% | Samostalna promena prenosa usporila je blok |
| D/E · Preciznost po sekundi | N = 280, po 10 replikacija | Varijansa sredine manja 76,21% za antitetičku i 13,76% za stratifikovanu metodu. RE 4,20 i 1,16 | Efekat zavisi od N i od statistike |
| F · Numerička referenca | Zasebnih 1.000 scenarija | 3.068,58 s, standardna greška 5,38 s | Referenca je procena sa sopstvenom greškom |
| G · Koliko košta adaptacija? | Pilot 20, cilj 30 s, po 5 replikacija, limit 280 | Obična štedi 21,65% vremena uz 5/5 pogodaka, antitetička 75,90% uz 2/5, stratifikovana 48,17% uz 2/5 | Ušteda uz promašaje ne daje istu preciznost |
| H/I · Da li je pretraga uspešna? | 280 matrica, 5 međustanica, CVaR95, λ = 1, po 5 merenja vremena | 2-opt i iscrpna pretraga biraju isti redosled uz 37 i 120 evaluacija | Jedan skup stanica, bez garancije za druge ture |
| J · Da li redosled pomaže na novim matricama? | 280 izdvojenih matrica, upareno poređenje | Sredina 9.684,51 → 6.002,13 s, smanjenje 38,02% | Procena po matrici, bez nove simulacije turista za svaki redosled |
| K1 · Zajednički doprinos implementacije i niti | 5 replikacija, isti N u svakoj kontroli, prosek 64,8 | Običan MC od polazne 1 niti do optimizovane 22 niti ubrzan 8,90× uz isti SE | Računski deo bez učitavanja mreže |
| K2 · Koliko rada za isti prag? | Cilj 30 s, po 10 replikacija u D | Antitetička 100 poziva za 9,08 s, obična 200 za 17,11 s, obe 10/10 | Prvi uspešni budžeti na zadatoj mreži vrednosti. Nema garancije za sledeći uzorak |

## Kako je sprovedeno merenje

Polazni commit je `3602b34` uz dopune za Task 4 u ovoj grani. Windows 11 build 26300, Intel Core Ultra 9 185H, 16 fizičkih jezgara, 22 logička procesora, 31,46 GiB RAM, Balanced, mrežno napajanje tokom svih zabeleženih koraka. GCC 15.2.0, C++17, Release (-O3 -DNDEBUG), OpenMP 4.5 i Python 3.14.0. Prošlo je 20/20 testova.

[Šablon](../configs/hpc/hpc_profile_smoke.yaml) zadaje mrežu Beograda, sintetičku potražnju, trajanje 7.200 s i korak 0,5 s. Fiksna pešačka tura za šest turista vodi od Trga republike preko Skadarlije, Tašmajdana i Muzeja Nikole Tesle do Slavije. Meri se kretanje i čekanje bez trajanja poseta. Simulator za svaki scenario daje vremena turista i matricu procenjenih vremena deonica. MC metode određuju uzorke i statističke težine. Optimizator bira redosled na treningu, a analiza zatim ocenjuje iste odluke na nezavisnim matricama.

Za A–C koristimo zajedničke ulaze (12345, interni početak 1001). Vremena su medijane tri ponovljena izvršavanja istog posla. Rasponi su minimum i maksimum. Promena redosleda broja niti smanjuje uticaj redosleda merenja. Nema odvojenog punog zagrevanja. D koristi seed 41001, G 42001–42004 i K kontrole 43001–43005. Za H/J/F glavni seedovi su 45001–45003, sa internim počecima 1000001, 2000001 i 3000001. Provere obuhvataju preklapanje tokova, jednakost uporedivih izlaza, parove, stratume, težine, sredine, varijanse, rep distribucije i računanje budžeta.

## A–C | Vreme izvršavanja

Za N = 28 optimizovani blok je prešao sa 17,410 na 2,169 s, a ceo ogled sa 19,921 na 4,855 s. Za N = 112 blok je prešao sa 60,417 na 8,540 s, a ceo ogled sa 63,055 na 11,273 s. Veći posao bolje raspoređuje trošak učitavanja mreže po scenariju. Pri 22 niti jaka efikasnost bloka je 36,48% i 32,16%. Krive pokazuju sve testirane brojeve niti. Rezultati od 8,03× za blok i 5,59× ukupno pripadaju različitim veličinama problema.

![Učitavanje mreže i izvođenje scenarija pri dva obima posla](../results/figures/task4/plots/phases.png)

Pri 22 niti i N = 28 polazna medijana bloka je 2,788 s. Samo promena prenosa uz izvoz daje 2,896 s, samo memorijske izmene 2,402 s, a kombinacija uz dynamic 1 daje 2,169 s. Static sa obe izmene traje 2,661 s. Serijska polazna implementacija prema paralelnoj optimizovanoj daje direktno 8,41× za blok i 4,29× ukupno pri N = 28. Poređenje koristi dva režima istog izvršnog fajla. [Skaliranje](../results/figures/task4/scaling.csv) · [Varijante](../results/figures/task4/plots/ablation.png) · [Slabo skaliranje](../results/figures/task4/plots/weak.png)

## D–F | Preciznost i rizik

Za svaku od tri metode izvedeno je 10 replikacija sa po 280 poziva. N = 20, 50, 100, 200 i 280 su prefiksi iste replikacije. Standardna greška (SE) koristi pojedinačne scenarije kod običnog MC, proseke parova kod antitetičke metode i varijanse sredina ponderisane kvadratima verovatnoća stratuma kod stratifikacije. Empirijska varijansa meri rasipanje deset procena između replikacija. Relativna efikasnost RE je odnos proizvoda te varijanse i prosečnog vremena za običnu i posmatranu metodu.

| Metoda pri N = 280 | Sredina (s) | Prosečni SE (s) | Empirijska varijansa sredine (s²) | RMSE prema F (s) | CVaR95 (s) | RE za CVaR95 |
|---|---:|---:|---:|---:|---:|---:|
| Obična | 3.058,15 | 10,26 | 155,64 | 15,77 | 3.429,93 | 1,00 |
| Antitetička | 3.056,34 | 6,09 | 37,02 | 13,53 | 3.453,40 | 1,13 |
| Stratifikovana | 3.062,13 | 10,30 | 134,22 | 12,75 | 3.447,10 | 1,43 |

Antitetička metoda ima najnižu varijansu procene sredine pri N = 280. Stratifikovana ima bolji RE za CVaR95 i najmanji RMSE prema konkretnoj referenci. Kod N = 20 i 50 stratifikacija povećava empirijsku varijansu sredine za 6,94% i 3,37%. Deset ponavljanja je malo za pouzdano rangiranje svih metoda, posebno za rizik u gornjih 5% distribucije. [Rezultati po veličini uzorka](../results/figures/task4/efficiency.csv)

Za [referentnu procenu](../results/figures/task4/reference.csv) približni 95% interval je 3.058,04–3.079,13 s, a CVaR95 je 3.449,64 s. Prosek šest turista premašio je rok od 3.000 s u 63,2% scenarija. Za pojedinačne turiste udeo je 58,02%. Ove dve verovatnoće i procena preko matrice za promenjen redosled opisuju različite događaje.

## G | Ušteda i verovatnoća dostizanja cilja

Pilot je nezavisan od glavnog uzorka i ulazi u broj poziva i vreme. Pogodak znači da je procenjena poluširina 1,96 × SE najviše ε. Taj kriterijum ne proverava pokrivenost nepoznate sredine. Svi fiksni kontrolni uzorci koriste 280 poziva.

![Broj poziva i ušteda uz broj pogodaka od pet pokušaja](../results/figures/task4/plots/adaptive_tradeoff.png)

Uz pilot 20 i ε = 60 s antitetička metoda troši 40 poziva i postiže 5/5 pogodaka. Uz ε = 20 s troši u proseku 120 poziva i pogađa 3/5, dok obična postiže 0/5 i stratifikovana 2/5. Čak i fiksne kontrole pri 20 s imaju 2/5, 5/5 i 1/5 redom za običnu, antitetičku i stratifikovanu metodu. Pri ε = 30 s promena pilota sa 20 na 40 daje 5→3, 2→2 i 2→1 pogodaka. Različiti seedovi i pet ponavljanja ograničavaju zaključak o uticaju pilota. [Sve konfiguracije sa promašajima i ograničenjima](../results/figures/task4/adaptive.csv)

## H–J | Od odluke na treningu do provere na novim matricama

Za svaku kombinaciju tri ili pet međustanica, cilja sredina + λ × SD ili sredina + λ × CVaR95 i λ iz skupa {0, 0,5, 1, 2} upoređena su četiri postupka. Svih 64 izbora sa 280 matrica treninga sačuvana su pre otvaranja validacionog skupa. Svaka ruta je ocenjena sabiranjem deonica na svakoj od 280 novih matrica. To je procena alternativnog redosleda. Zbir može preći horizont simulacije koja je proizvela matricu.

Za tri međustanice početni redosled je već optimalan, sa validacionom sredinom 3.019,73 s i CVaR95 od 3.314,52 s. Za pet međustanica početni redosled ide od Trga republike preko Hrama Svetog Save, Skadarlije, Kalemegdana, Tašmajdana i Muzeja Nikole Tesle do Slavije. Pretraga bira **Trg republike → Kalemegdan → Skadarlija → Tašmajdan → Muzej Nikole Tesle → Hram Svetog Save → Slavija**.

| Postupak, CVaR95 i λ = 1 | Trening (s) | Validacija (s) | Validacioni CVaR95 (s) | Evaluacije | Medijana pretrage (ms) |
|---|---:|---:|---:|---:|---:|
| Početni redosled | 9.602,98 | 9.684,51 | 10.650,67 | 1 | 0,0226 |
| Najbliži sused | 8.848,16 | 8.922,96 | 9.806,73 | 16 | 0,1490 |
| Najbliži sused i 2-opt | 5.951,79 | 6.002,13 | 6.600,95 | 37 | 0,3574 |
| Iscrpna pretraga | 5.951,79 | 6.002,13 | 6.600,95 | 120 | 1,8246 |

Uparena razlika od početne rute iznosi −3.682,38 s uz SE 10,59 s. Najbliži sused ima 48,62% veću vrednost cilja od optimuma na treningu. Kod pet međustanica sve rute premašuju prag od 3.000 s na svakoj validacionoj matrici. Prag zato ne razlikuje te rute. Za oba broja međustanica optimum je isti za sve λ i oba kriterijuma. Dobit potiče od redosleda. [Sve odluke](../results/figures/task4/route_scores.csv) · [Uticaj λ i raspodela trajanja](../results/figures/task4/plots/risk_5.png)

![Vremena na treningu i nezavisnim matricama](../results/figures/task4/plots/routes_5.png)

## K | Direktno poređenje sistema

**K1.** Unapred odabrana adaptivna antitetička politika iz G sa pilotom 20 i ε = 30 s određuje ukupne budžete 88, 50, 98, 40 i 48. U svakoj replikaciji svih šest konfiguracija koristi isti broj poziva. A–C dele ulaze. Vreme obuhvata generisanje, simuliranje sa matricama i statistiku. Inicijalno učitavanje mreže i završni izvoz su izvan ovog merenja.

| Konfiguracija | Vreme (s) | A / vreme | SE (s) | Empirijska varijansa (s²) | RE prema A | Pogoci do 30 s |
|---|---:|---:|---:|---:|---:|---:|
| A · obična, polazna, 1 nit | 46,286 | 1,00× | 21,05 | 770,00 | 1,00 | 0/5 |
| B · obična, optimizovana, 1 nit | 44,572 | 1,04× | 21,05 | 770,00 | 1,04 | 0/5 |
| C · obična, optimizovana, 22 niti | 5,200 | 8,90× | 21,05 | 770,00 | 8,90 | 0/5 |
| D · antitetička, 22 niti | 5,620 | 8,24× | 14,00 | 66,54 | 95,30 | 2/5 |
| E · stratifikovana, 22 niti | 5,256 | 8,81× | 21,79 | 558,13 | 12,15 | 0/5 |
| F · adaptivna antitetička, 22 niti | 7,245 | 6,39× | 17,95 | 269,86 | 18,23 | 2/5 |

Odnos vremena je količnik izmerenih proseka. RE 95,30 uključuje nestabilnu procenu varijanse iz samo pet različitih budžeta. Vremensko ubrzanje D iznosi 8,24×. C je najbrži, a D ima najmanji prosečni SE. [Rezultati po replikaciji](../results/figures/task4/combined_replications.csv)

![Preciznost i vreme za svako merenje](../results/figures/task4/plots/precision_cost.png)

**K2.** Kao dodatnu opisnu proveru tražimo najmanji od pet budžeta iz D pri kojem je 1,96 × SE ≤ 30 s u svih deset replikacija. Za običnu metodu dobijamo N = 200, prosečnu poluširinu 23,76 s i vreme 17,11 s. Antitetička dostiže isti prag pri N = 100, 19,54 s i 9,08 s. Stratifikovana ga dostiže pri N = 200, 23,88 s i 17,21 s. Antitetička sa 50 poziva uspeva u 6/10 pokušaja. Odabir na ovim podacima ne određuje tačan minimum i zahteva nezavisnu potvrdu. [Merenja za računanje praga](../results/figures/task4/mc_replications.csv)

U odvojenoj seriji G pri istom cilju adaptivna antitetička metoda troši prosečno 64,8 poziva i 7,25 s sa pilotom, ali dostiže cilj samo 2/5 puta. Njeno kraće vreme zato ne pripisujemo ubrzanju pri pouzdano istoj preciznosti. Obična adaptivna sa pilotom 20 postiže 5/5 sa 196 poziva i 17,77 s.

## Obuhvat i reprodukcija

- [Dnevnik izvođenja](../results/eksperimenti.md) odvaja kratku proveru, minimalnu kampanju, prekinuti prvi pokušaj standardne kampanje i uspešnu seriju `final_standard_20261227_170339`. Raniji prekid u A_112_1_1 nema zabeležen uzrok. Za ovaj izveštaj korišćena je samo sesija `session_20261227_170339_651128`. Minimalna i standardna kampanja koriste iste matrice validacije i deo istih seedova, pa se njihova ponavljanja ne sabiraju.
- [Profil extended](../configs/hpc/final_campaign.json) ostaje opcija za N = 280 pri jakom skaliranju, 20 replikacija u D, referencu od 2.000 scenarija i dodatne kombinacije pilota. Broj replikacija po podešavanju G i za K ostaje pet. Obim validacije ruta je isti. Rezultate sa drugog hardvera prikazati zasebno.
- Za ponavljanje su potrebni [lokalni podaci](PODACI.md), CMake, Ninja, GCC sa OpenMP i Python sa paketima iz requirements.txt. [Uputstvo za nastavak](INTEGRACIJA.md#task-4--pokretanje-i-nastavak) opisuje čuvanje svakog pokušaja. U PowerShell-u iz korena projekta prva komanda ispisuje plan, a druga pokreće novu kampanju.

```powershell
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode standard -Plan
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode standard
```

Svih 21 parova [PNG i SVG grafikona](../results/figures/task4/plots/) može se ponovo napraviti samo iz objavljenih tabela. Za odredište izabrati nov direktorijum u postojećem folderu.

```powershell
python tools/plot_final.py results/figures/task4 task4-grafikoni
```
