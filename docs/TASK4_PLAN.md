# Task 4 | Plan pre merenja

Plan čuva prvobitne procene. [Završena standardna kampanja](TASK4_IZVESTAJ.md) trajala je 78 minuta i 9 sekundi. Profil extended nije pokrenut.

27.12.2026, grana milica/integracija, polazni commit 3602b34. Tehnički rok 28.12. u 18 h. Izvršiti samo proveru dok se ne odobri odgovarajuća kampanja. Predlozi trajanja su za AC i režim Balanced. Proba na bateriji ima posebnu evidenciju.

## Obavezna kampanja (minimal)

| ID | Pitanje i konfiguracija | N i ponavljanja | Niti | Pozivi | Okvirno min | Rezultat | Prioritet i preduslov |
|---|---|---|---|---:|---|---|---|
| A | Jako skaliranje, export, dynamic 1, optimizovano | 28 i 56, 3 merenja | 1,4,8,16,22 za 28 i 1,8,16,22 za 56 | 1092 | 5–10 | Medijane bloka i celog ogleda, rasponi, ubrzanje, efikasnost i protok | P0, Release i testovi |
| C | Polazni režim pri 1 i p*, samo export, samo memorija i static na p*. Kombinovana tačka iz A | 28, 3 | 1 i p* | 420 | 2–5 | Isti seedovi, odvojeni uticaji i odnos ukupnih vremena | P0, A |
| D/E | Poređenje metoda na istim budžetima i RE sredine i CVaR | Prefiksi 20,50,100 iz 100, 5 replikacija | p* | 1500 | 3–7 | Empirijska varijansa, širina, rizik, VRF, VR%, RE | P0, A |
| G | Pilot 20, ε = 40 s, minimum 20, tri metode sa fiksnom i adaptivnom politikom | Limit i fiksno 100, 5 replikacija | p* | ≤3000 | 5–12 | Traženi, glavni i ukupan N, vreme i pogoci | P0, A |
| H/I | Izbor ruta sa 3 i 5 međustanica na istim matricama. SD i CVaR, λ = 0, 0,5, 1, 2 | 280 trening, vremena solvera 5 puta | p* i serijski solver | 280 | 1–2 | Redosledi, trošak, broj evaluacija, razlika od optimuma | P0, A |
| J | Uparena provera zamrznutih ruta | 280 novih matrica | p* | 280 | 1–2 | Rizik, odstupanja i razlike na zajedničkom skupu | P0, H/I |
| K | Pet fiksnih kontrola pri realizovanom ukupnom budžetu antitetičke adaptivne metode iz prve G serije | N ≤ 100, 5 replikacija | 1 i p* | ≤2500 | 12–25 | K1 isti stvarni N u replikaciji, K2 zajednička ε uz iskazivanje promašaja | P0, A i G |

Ukupno najviše 9072 poziva. Oko 30–65 min sa proverama i rezervom. p* unapred definišemo kao najbrži po medijani bloka za N = 28, uz manje p pri izjednačenju. Za druge veličine posebno objaviti njihov optimum. Poređenje implementacije koristi iste tačke A i C. Prethodna ablation serija N = 8 ostaje zasebna. Promena redosleda p između ponavljanja, bez dodatnog punog warm-up-a jer je cilj i trošak od pokretanja sa ponovnim učitavanjem mreže. Kratka prethodna provera zagreva sistemske keševe. Vremena nisu nezavisne statističke replikacije.

## Proširenje i opcije

| ID | Standard | Extended | Ispis i zavisnost |
|---|---|---|---|
| A | 28 i 112, po 3 puta za 1,2,4,8,12,16,20,22 niti. 3360 poziva, 12–25 min | Dodati 280, ukupno 10080, 30–65 min | P0, isto kao A |
| B | 4 po niti, 1,2,4,8,16,22, 3 puta. 636 poziva, 2–5 min | Isto | P1, slaba efikasnost i protok, posle A |
| C | Kao minimal, 420, 2–5 min | Isto | P0, A |
| D/E | 20/50/100/200/280, 10 replikacija, 8400, 14–32 min | 20 replikacija, 16800, 28–65 min | P0, A |
| F | 1000 nezavisnih scenarija, 2–5 min | 2000, 4–9 min | P1, p*, numerička referenca i RMSE prema njoj za D |
| G | Pilot 20 za ε 30, 60 i 20 s, zatim pilot 40 za 30 s, sve 5 puta sa limitom 280. ≤33600, 55–125 min | Oba pilota za sve tri ε. ≤50400, 85–190 min | P0 i P1, A, pogoci i uštede |
| H/I/J | Kao minimal, 560, 2–4 min | Isto | P0, H/I pre J |
| K | Do 280, 5 puta, ≤7000, 35–70 min | Isto | P0, A i prva serija G |

Standard okvirno 2–4,5 h, extended 3–7 h na napajanju. Procene koriste dolazni trošak mreže 2,4–3,3 s, raspon 0,09–0,18 s po pozivu pri više niti i oko 0,5–0,9 s pri jednoj niti iz prethodnih malih merenja. Za veće N dopuštamo širi raspon zbog promene trajanja scenarija, opterećenja i izlaza. Proveriti vreme prvog bloka i korigovati plan pre dodatnih serija. Nema pretpostavke da linearna projekcija važi kao rezultat. Opcioni P2 test sa dvostrukim brojem turista ostaviti za zasebno odobrenje. Minimalna serija ne daje nezavisnu referencu F ili punu procenu uticaja veličine pilota.

## Kratka provera

Smoke koristi A sa N = 8 i 1/4 niti, C na 1 i izabranom p, D sa 6 i 8 poziva u dve replikacije, G sa pilotom 20, minimumom 6 i ukupnim limitom 32 za ε = 80 s u jednoj replikaciji. H i J po 12, K sa po jednim realizovanim budžetom. Samo test formata, nezavisnosti, računanja i grafikona. Na bateriji planirati približno 4–10 min sa učitavanjem mreže. Ne donositi odluku o finalnoj politici na osnovu smoke serije.

### Provera procene posle smoke serije

Tokom merenja računar je bio na napajanju. Uključene su i kratke provere B sa 4 i 8 scenarija i F sa 16 nezavisnih scenarija. Od najviše 508 poziva realizovana su 483. Za N = 28 u K polazna serijska kontrola trajala je 19,63 s, optimizovana 16,62 s i optimizovana na četiri niti 4,74 s. To je oko 0,70, 0,59 i 0,17 s po pozivu u merenom delu. Dosadašnje procene trajanja ostaju radni rasponi. Standard obuhvata najviše 54.976, a extended 87.896 poziva. [Rezultati provere](TASK4_SMOKE.md).
