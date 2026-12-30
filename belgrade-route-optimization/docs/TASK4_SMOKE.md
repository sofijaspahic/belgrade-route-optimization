# FineTech | Task 4 — provera integrisanih eksperimenata

Ovo je zapis početne provere. [Završeni izveštaj standardne kampanje](TASK4_IZVESTAJ.md) sadrži rezultate sa većim uzorcima.

**27.12.2026. Kratka kampanja (smoke).** Završeno je 21 od 21 koraka, sa 483 poziva simulatora od planiranih najviše 508. Nije bilo nezavršenih tura. Zbir trajanja uspešnih pokretanja programa iznosi oko 178 s, bez pauze za ispravku, builda, testova i naknadne analize. [Plan većih serija](TASK4_PLAN.md) čeka odobrenje. Sva merenja ispod služe proveri postupka.

## Šta merimo

1. Koliko se skraćuju paralelni deo i ceo ogled kada se menjaju broj niti, broj scenarija, prenos matrica i memorijske operacije (A–C)?
2. Kolika je preciznost po utrošenoj sekundi pri istom broju poziva i koliko često adaptivni proračun uz pilot pogađa cilj (D–G)?
3. Da li izbor metode pretrage ili težine rizika menja redosled i rezultat na novim matricama (H–J)?
4. Šta dobijamo u odnosu na polazni serijski MC kada izmerimo svaku kombinaciju direktno (K)?

Simulator proizvodi pojedinačna vremena i matrice po scenariju. Monte Carlo metode određuju uzorke i način procene neizvesnosti. Optimizator bira redosled na skupu za trening. Zasebne matrice za proveru omogućavaju poređenje odluka bez ponovnog biranja rute.

## Protokol

- Grana `milica/integracija`, osnova `3602b34` uz lokalne dopune za Task 4. Windows 11 build 26300, Intel Core Ultra 9 185H, 16 fizičkih i 22 logičke jezgre, 31,46 GiB RAM, Balanced, napajanje iz mreže tokom merenja. GCC 15.2.0, C++17, Release (-O3 -DNDEBUG), OpenMP 4.5. Pre i posle izmena prošlo je 20/20 CTest testova.
- [Osnovna konfiguracija](../configs/hpc/hpc_profile_smoke.yaml) i [rasporedi](../configs/hpc/final_campaign.json). Beograd, sintetička potražnja, devet stohastičkih ulaza, 7.200 s, korak 0,5 s. Pešačka tura šest turista od Trga republike preko Skadarlije, Tašmajdana i Muzeja Nikole Tesle do Slavije. Meri se vreme kretanja i čekanja bez trajanja poseta. Rok je 3.000 s.
- A–C koriste iste ulaze i interne seedove za uporedive konfiguracije (12345 i početni 1001). D koristi 41001, G 42001, K kontrole 43001, H/J/F redom 45001/45002/45003 i početne interne seedove 1000001/2000001/3000001. Ponovljeno merenje istih ulaza ne povećava broj nezavisnih statističkih replikacija.
- Provere obuhvataju nezavisnost tokova po konstrukciji i odsustvo neželjenog preklapanja seedova, identičnost uporedivih izlaza, broj turista, antitetičke parove, pripadnost stratumima i težine. Iz izvezenih podataka ponovo se računaju sredine, standardne greške (SE), pilot-varijanse, intervali i rizik. Provera seedova sama po sebi ne dokazuje statističku nezavisnost.

## A–C | Paralelizacija i implementacija

Jedno merenje po tački, osam scenarija. Polazni režim koristi prethodni put kroz isti Release program. Optimizovani režim koristi memorijske izmene, direktan prenos i izvoz matrica. Raspodela je dynamic sa korakom 1 osim posebno označene provere.

| Režim | Niti | MC blok, s | Ceo ogled, s |
|---|---:|---:|---:|
| Polazni | 1 | 5,896 | 8,704 |
| Polazni | 4 | 1,993 | 4,749 |
| Samo promena prenosa | 4 | 2,049 | 4,703 |
| Samo memorijske izmene | 4 | 1,593 | 4,286 |
| Optimizovani | 1 | 4,989 | 7,816 |
| Optimizovani | 4 | 1,520 | 4,132 |
| Optimizovani, static | 4 | 1,479 | 4,205 |

Pri istoj optimizovanoj implementaciji prelazak sa jedne na četiri niti daje **3,28×** za blok (82,0% efikasnosti) i **1,89×** za ceo ogled. Učitavanje mreže ostaje deo ukupnog vremena. Na četiri niti kombinovane izmene smanjile su vreme bloka za 23,75% i celog ogleda za 12,99%. Promena prenosa zasebno je produžila blok. Pri slabom skaliranju sa četiri scenarija po niti, za jednu i dve niti, efikasnost bloka je 73,67%.

Četiri niti su izabrane samo između 1 i 4 u A. Razlika između static i dynamic je premala da se iz jednog merenja izabere raspodela. [Task 3](TASK3_IZVESTAJ.md) obuhvata druge veličine i veći broj niti. Njegovi rezultati ostaju odvojeni dok se ne ponove merenja za više N. [Tabela vremena](../results/figures/task4_smoke/scaling.csv)

## D–F | Preciznost pri istom radu

D koristi dve nezavisne replikacije po metodi, sa prefiksima 6 i 8 istih poziva unutar replikacije. Prefiksi nisu nezavisni. Za N = 8 prosečni SE sredine bio je 62,97 s za običan MC, 27,57 s za antitetički i 27,62 s za stratifikovani. Jedinica za antitetički SE je prosek para. Kod stratifikacije sabiraju se varijanse sredina po stratumima pomnožene kvadratima njihovih verovatnoća.

Relativna efikasnost RE deli proizvod empirijske varijanse i prosečnog vremena običnog MC istim proizvodom druge metode. Za sredinu su dobijeni RE 518,65 i 1,97, a za CVaR95 svega 0,011 i 0,202. **Prvi odnos je nestabilan** jer su se dve antitetičke sredine slučajno skoro poklopile (varijansa 5,69 s² naspram 3.143,07 s²). Sa po dve replikacije varijansa ima samo jedan stepen slobode. Kod osam jednako ponderisanih scenarija gornjih 5% određuje samo maksimum. [Podaci o efikasnosti](../results/figures/task4_smoke/efficiency.csv)

F je provera računanja odstupanja prema nezavisnoj proceni na 16 scenarija. Sredina je 3.018,57 s, SE 33,74 s, približni 95% interval 2.952,44–3.084,69 s. I sama referenca ima grešku. Udeo scenarija sa prosekom iznad roka je 56,25%, a udeo pojedinaca iznad roka 50%. To su dva različita pitanja.

## G | Da li se pilot isplatio?

Za svaku metodu fiksna kontrola ima 32 poziva. Adaptivna koristi 20 pilot-poziva i najmanje šest novih poziva, uz ukupni limit 32. Pilot ulazi u trošak. Cilj je poluširina približnog 95% intervala 1,96 × SE ≤ 80 s. Po jedna replikacija.

| Metoda | Traženo u glavnoj fazi | Izvršeno sa pilotom | Poluširina fiksno / adaptivno, s | Ušteda vremena |
|---|---:|---:|---:|---:|
| Obična | 31 | 20 + 12 | 52,50 / 136,18 | 5,94% |
| Antitetička | 8 | 20 + 8 | 31,72 / 36,87 | 3,50% |
| Stratifikovana | 11 | 20 + 11 | 66,85 / 159,24 | −3,70% |

Sve tri fiksne kontrole dostigle su cilj. Među adaptivnim metodama uspela je samo antitetička, sa 12,5% manje poziva. Običnu je ograničio budžet, a stratifikovana je promašila cilj iako je izvršila traženi broj poziva. Pogodak poluširine ne meri pokrivenost stvarne sredine intervalom. [Podaci o adaptaciji](../results/figures/task4_smoke/adaptive.csv)

## H–J | Izbor i nezavisna provera rute

Na 12 matrica za trening upoređeni su početni redosled, iscrpna pretraga, najbliži sused i najbliži sused sa 2-opt. Ciljevi su sredina + λ × SD i sredina + λ × CVaR95 za λ iz skupa {0, 0,5, 1, 2}. Za tri i pet međustanica iscrpno se proverava 6 i 120 permutacija. Pre izračunavanja rezultata na 12 novih matrica sačuvana su sva 64 izbora. Vremena pretrage su medijane pet merenja.

| Međustanice i postupak | Sredina na treningu, s | Sredina na proveri, s | CVaR95 na proveri, s | Preko roka |
|---|---:|---:|---:|---:|
| 3, početna i optimalna | 2.987,74 | 3.022,04 | 3.310,66 | 50% |
| 5, početna | 9.575,73 | 9.692,86 | 10.660,14 | 100% |
| 5, najbliži sused | 8.820,31 | 8.931,50 | 9.797,05 | 100% |
| 5, iscrpna i 2-opt | 5.933,06 | 6.006,74 | 6.596,18 | 100% |

Tabela koristi CVaR95 sa λ = 1. Za pet međustanica pretraga je izabrala Trg republike → Kalemegdan → Skadarlija → Tašmajdan → Muzej Nikole Tesle → Hram Svetog Save → Slavija. Uparena razlika u odnosu na početni redosled je −3.686,12 s (SE 72,72 s). 2-opt je ocenio 37 kandidata i našao isti redosled kao iscrpna pretraga. Najbliži sused je na treningu imao 48,60% veću vrednost cilja od optimuma.

**Promena težine rizika nije promenila optimum.** Poboljšanje se može pripisati promeni redosleda. Za pet međustanica prag od 3.000 s ne razlikuje rute. Svaka procena predstavlja zbir deonica na istoj matrici scenarija. Alternativni redosledi nisu ponovo simulirani sa agentima. Zbir može premašiti horizont simulacije iz koje potiče matrica. Uz 12 matrica CVaR95 je maksimum. [Sve odluke i uparene razlike](../results/figures/task4_smoke/route_scores.csv)

![Trening i nezavisna provera za pet međustanica](../results/figures/task4_smoke/routes_5.png)

## K | Zajedničko poređenje na 28 poziva

Unapred izabrana antitetička adaptivna politika iz G odredila je budžet od 28 poziva, uključujući pilot. Pet kontrola pokrenuto je na tom budžetu. Prve tri dele obične MC ulaze. Meri se generisanje, izvođenje scenarija sa matricama i statistika, bez inicijalnog učitavanja mreže i naknadnog izvoza rezultata. Oznake redova važe unutar K.

| Varijanta | Niti | Vreme, s | Odnos vremena A prema varijanti | SE sredine, s |
|---|---:|---:|---:|---:|
| A · obična, polazna | 1 | 19,631 | 1,00× | 39,12 |
| B · obična, optimizovana | 1 | 16,617 | 1,18× | 39,12 |
| C · obična, optimizovana | 4 | 4,742 | 4,14× | 39,12 |
| D · antitetička | 4 | 4,957 | 3,96× | 13,57 |
| E · stratifikovana | 4 | 5,125 | 3,83× | 26,57 |
| F · antitetička, adaptivna | 4 | 5,604 | 3,50× | 18,81 |

K1 neposredno poredi jednaki rad. C je bio najbrži, D je imao najmanji procenjeni SE. Za K2 svih šest poluširina u ovoj realizaciji bilo je ispod 80 s. Jedna realizacija ne omogućava procenu empirijske varijanse, pouzdanosti dostizanja cilja ili najmanjeg vremena potrebnog za zadatu preciznost. [Zbirna tabela](../results/figures/task4_smoke/combined.csv)

![Vreme i preciznost pri jednakom budžetu](../results/figures/task4_smoke/combined.png)

## Ograničenja i reprodukcija

Prvi pokušaj prekinut je posle H_train jer se ključ `attractions` javlja i u katalogu i u opisu ture. Generisanje sada menja samo opis ture. Nastavak je iskoristio devet sačuvanih koraka. Naknadna provera svih 21 koraka ponovo je proizvela tabele i 11 parova PNG/SVG bez dodatnih simulacija. Evidencija prekida je sačuvana.

Pripremiti [podatke](PODACI.md), alatke CMake, Ninja, GCC sa OpenMP i Python sa paketima iz requirements.txt. Iz korena projekta u PowerShell-u pokrenuti sledeće komande za pregled plana i novu kratku proveru.

```powershell
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode minimal -Plan
.\POKRENI_FINALNE_EKSPERIMENTE.ps1 -Mode smoke
```

Za ovaj lokalni ogled koren je `results/outputs/final_smoke_20261227_1520`, a proverena analiza `session_20261227_152713_615407`. Uz svaki pokušaj čuvaju se konkretan YAML i log. U korenu su events.jsonl i frozen_routes.csv. U sesiji su plan.csv, index.json, checks.json, tabele i grafikoni. [Pokretanje i nastavak](INTEGRACIJA.md#task-4--pokretanje-i-nastavak).

**Zaključak provere.** Vreme izvršavanja se meri za isti rad. Ušteda rada računa se brojem poziva, uključujući pilot. Preciznost procene proverava se kroz SE i varijansu između replikacija. Kvalitet odluke se meri na novim matricama. Nijedno od ova četiri svojstva samo po sebi ne garantuje ostala. Za zaključke o skaliranju, riziku i efikasnosti potrebna je odobrena kampanja sa ponavljanjima.
