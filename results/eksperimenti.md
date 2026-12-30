# Experiments

| date | config | routing | threads | spawned | finished | crowd delay mean [s] | crowd delay p95 [s] | detour [m] | max density [1/m2] | busiest street | ms/step | comment |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2026-11-27 16:02 | configs/baseline.yaml | shortest | 8 | 5940 | 2588 | 2.9 | 13.0 | -30.6 | 0.13 | footway | 3.598 |  |
| 2026-11-27 23:08 | configs\palata_nauke_city.yaml | shortest | 22 | 74 | 0 | 0.0 | 0.0 | 0.0 | 0.06 | footway | 0.143 |  |

## Full-city stabilizacija 2026-12-01

| scenario | trajanje [s] | turisti generisani | završeni | delimični | posete | red violations | overlaps | sim vreme [s] |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `belgrade_tourist.yaml` | 3600 | 3 | 1 | 2 | 9 | 0 | 0 | 9.84 |
| `belgrade_central.yaml` | 2400 | 20 | 20 | 0 | 40 | 0 | 0 | nije sačuvano u logu |
| `belgrade_full.yaml` | 600 | 40 | 0 | 0 | 0 | 0 | 0 | 7.90 |

Kratak full-city scenario je namerno kraći od prvog turističkog segmenta;
`tourist_metrics.csv` ga označava kao kraj simulacije, ne kao neuspeh rute.

## Congestion-aware posle ispravke (2026-12-02)

`belgrade_central.yaml`, 20 turista, walking. Prvo pokretanje `shortest_distance`
daje `congestion_snapshots.csv`, drugo `congestion_aware_time` sa tim fajlom
(isti seed). Pre ispravke je congestion-aware za seed 20261130 davao 2005 s.

| seed | čekanje SD [s] | čekanje CA [s] | vreme SD [s] | vreme CA [s] |
|---|---:|---:|---:|---:|
| 20261130 | 84,6 | 38,1 | 1754,0 | 1732,0 |
| 1 | 102,0 | 64,3 | 1774,6 | 1762,5 |
| 2 | 89,5 | 66,7 | 1774,4 | 1782,1 |
| 3 | 97,1 | 62,6 | 1789,9 | 1782,4 |
| 4 | 100,1 | 46,7 | 1761,3 | 1731,8 |

Čekanje je manje u svih 5 seedova; ukupno vreme je manje u 4 od 5 (prosečno
−12,7 s), jer zaobilazak semafora produžava pešačenje.

## Sintetički Monte Karlo

| Datum | Konfiguracija | Rezultat |
|---|---|---|
| 2026-12-09 | `configs/hpc/antithetic_synthetic.yaml`, funkcija u², 1.000 ponavljanja, 200 evaluacija po metodi u svakom ponavljanju | RMSE: 0,0214653 obični MC, 0,00762199 antitetički. Odnos empirijskih varijansi 7,92821. Prosečna korelacija izlaza u paru −0,877308. |

## Optimizacija redosleda obilaska

Mapa: OSM izvod centra od 24. 7. 2026, ne referentni timski snimak. Detalji su u
[docs/OPTIMIZACIJA.md](../docs/OPTIMIZACIJA.md).

| Datum | Konfiguracija | Rezultat |
|---|---|---|
| 2026-12-23 | `configs/hpc/optimization_synthetic.yaml`, 20 primera po veličini, 100 scenarija, λ = 1 | Odstupanje od optimuma sa 8 međulokacija: bazni redosled 101,4 %, Nearest Neighbor 22,7 %, 2-opt 6,0 %. |
| 2026-12-23 | `configs/hpc/optimization_central.yaml`, trening 1001–1010, evaluacija 2001–2005 | Bazni redosled je optimalan za svako λ. Simulator: 3.689 s, čekanje 63 s, završeno 100 %. |
| 2026-12-23 | `configs/hpc/optimization_popularity.yaml`, isti seedovi | Vreme u simulatoru: bazni redosled 8.396 s, Nearest Neighbor 8.750 s, 2-opt i egzaktna metoda 5.797 s. |

## Osnovni Monte Karlo

Okruženje: virtuelna mašina, 2 logička procesora. Detalji su u [docs/MONTE_CARLO.md](../docs/MONTE_CARLO.md).

| Datum | Konfiguracija | Rezultat |
|---|---|---|
| 2026-12-26 | configs/hpc/monte_carlo_ture.yaml, 2 niti, trening 1001–1280, provera 2001–2030, λ = 1 | Matrice: početni redosled 8.099,9 s (SD 415,5), izabrani 5.712,1 s (SD 291,9). Simulator: 8.451,8 s i 5.777,9 s, ušteda 2.674,0 s (95% interval 2.612,6–2.735,3 s). Oko 99,8% varijanse izabranog redosleda dolazi od pretpostavljene brzine hoda. |
| 2026-12-26 | configs/hpc/monte_carlo_benchmark.yaml, 32 scenarija, 3 ponavljanja | Medijane za 1, 2, 4 i 8 niti: 302,2 s, 186,1 s, 182,9 s i 247,9 s. Matrice su iste. Mašina ima samo 2 procesora. |

## 2026-12-27 — Provere integracije, Release, GCC 15.2

| Konfiguracija | Provera | Ishod |
|---|---|---|
| configs/hpc/integracija.yaml | 8 trening scenarija na 1 i 4 niti, 4 nova scenarija, λ = 1, CVaR95. Dva pokretanja sa istim seedovima. | Iste matrice na oba broja niti. Oba programa biraju početni redosled. Na proveri 24/24 završena obilaska po redosledu i prosek 3012,98 s. Uzorak je premali za procenu repa ili zaključak o ubrzanju. |
| configs/hpc/milica_replay.yaml | 4 niti, seed 20261201 | Zapisana putanja sa završnim stanjem turista. |
| tests/data/integration.yaml.in | Sintetička mreža, 2 + 2 scenarija, zatim skraćen horizont na 120 s | Redosled A–C–B–D promenjen je u A–B–C–D. Kod skraćenog horizonta broje se nezavršene ture, a procene rizika ostaju prazne. |

## 2026-12-27 — Provera stratifikacije u Release konfiguraciji

| Konfiguracija | Izvršeno | Rezultat |
|---|---|---|
| tests/test_stratified.cpp | U², N = 20, 1200 replikacija po metodi, početni seedovi 81000 i 91000 | Empirijske varijanse 0,00421788 i 0,000786657 u skladu sa kontrolnim modelom |
| tests/data/integration.yaml.in i tests/stratified_threads.cmake | Master 711, N = 6 i 10, dve replikacije, 1 i 2 niti | Reproduktivni rezultati, provera nevalidnih verovatnoća |
| configs/hpc/stratified_smoke.yaml | Master 2711, 8 po metodi, jedna replikacija, 1 i 4 niti | Ista 24 scenarija i 144 individualna ishoda, svi završeni. Ponovljena provera sa 4 niti |
| configs/hpc/stratified_small.yaml | Master 2712, 4 niti, N = 20 i 28, dve replikacije | 168 poziva, 7/14/7 po stratumu za 28. RE sredine za stratifikaciju 2,234, RE CVaR95 0,201. Samo provera obračuna |
| configs/hpc/parovi_proba.yaml | Izvorni paired_mc, 20 po metodi, dve replikacije, 8 niti | 80 sirovih zapisa se poklapa sa prethodnim lokalnim ogledom |

[Metodologija](../docs/ISTRAZIVANJE.md) i [rezultati](../docs/TASK1_IZVESTAJ.md). Veliki ogled nije pokrenut.

## 2026-12-27 — Adaptivni uzorak za sredinu

| Konfiguracija | Parametri | Rezultat |
|---|---|---|
| `tests/test_adaptive_sampling.cpp` | Analitički test U², seed 4201, 1000 replikacija po metodi, ε = 0,06 | Pokrivenost intervala za običnu, antitetičku i stratifikovanu metodu iznosi 94,1%, 90,5% i 92,5%. |
| `tests/data/integration.yaml.in` + `tests/adaptive_threads.cmake` | Sintetička mreža, seed 550, 1 i 2 niti, dodatni horizont 120 s | Isti pilot, N, uzorci, statusi i matrice. Proveren tretman nezavršenih tura. |
| `configs/hpc/adaptive_smoke.yaml` | Seed 2811, 4 niti, 1 replikacija, ε = 120 s, matched uključen | 128 poziva. Cilj su dostigle 2/3 adaptivne, 3/3 fiksne i 3/3 dodatne kontrolne probe. Folder `adaptive_smoke_20261227_124340_062`. |
| `configs/hpc/adaptive_small.yaml` | Seed 2812, 4 niti, 2 replikacije, ε = 80 s | Adaptivno 121 poziv i 2/6 pogodaka, fiksno 192 poziva i 6/6 pogodaka. Folder `adaptive_small_20261227_124542_481`. |

[Izveštaj o probama](../docs/TASK2_IZVESTAJ.md). Završna konfiguracija nije izvršena.

## 2026-12-27 — HPC na laptopu, Task 3

Intel Core Ultra 9 185H, 16 jezgara, 22 logička procesora, OpenMP 4.5, GCC 15.2.0, Release. Master 12345 i prvi interni seed 1001. Svaki folder ispod je relativan u odnosu na `results/outputs/` i sadrži konkretan YAML. Za kampanje važi običan MC osim poslednje provere. Prijavljena vremena bloka su u sekundama.

| Konfiguracija iz configs/hpc | Folder i parametri | Ishod |
|---|---|---|
| integracija.yaml | hpc_original_241a3d7, N = 8, evaluacija 0, p = 1/2/4/8 | Izvorna verzija, 5,069 / 3,328 / 1,870 / 1,143 s. Identični rezultati |
| hpc_profile_smoke.yaml | hpc_instrumented_241a3d7, N = 8, p = 4 | Učitavanje 2,654 s, blok 1,989 s. Zbir simulacionih koraka 3,203 s, generisanje matrica 2,425 s |
| hpc_ablation.yaml | hpc_schedule_t3, pet politika, N = p = 8 | Static 1,051 s, dynamic 1/2/4 redom 1,101 / 1,964 / 3,942 s, guided 1,197 s |
| hpc_ablation.yaml | hpc_ablation_t3, šest varijanti, N = p = 8, tri ponavljanja | Polazno 1,407 s, samo memorija 1,052 s, kombinovano sa izvozom 1,027 s. Sam static sporiji u ponavljanjima |
| hpc_strong_scaling.yaml | hpc_strong_t3, N = 8, p = 1/2/4/8, dva ponavljanja | Optimizovano sa izvozom. Medijane bloka 5,328 / 3,136 / 1,942 / 1,396 s |
| hpc_strong_scaling.yaml | hpc_strong28_t3, N = 28, p = 1/4/8/16/22 | Blok najbrži na 22 niti, 2,401 s. Ukupno najbrže na 16 niti, 5,131 s |
| hpc_weak_scaling.yaml | hpc_weak_t3, N₀ = 4, p = 1/2/4 | Efikasnost bloka 100% / 75,7% / 90,8% |
| hpc_profile_smoke.yaml | hpc_size_t3, p = 8, N = 8/28 | Blok 0,984 / 3,664 s |
| hpc_ablation.yaml | hpc_overhead_t3, N = p = 8, dva ponavljanja | Isključeni dodatni tajmeri 1,357 s, uključeni 1,370 s |
| hpc_profile_smoke.yaml | hpc_ps_t3, antitetički, p = 4, N = 8, guided 1, export, optimizovano bez detaljnih tajmera | Warm-up 1,405 s, merenje 1,216 s. Isti rezultat |
| tests/data/integration.yaml.in | hpc_profiles, stratified_threads, adaptive_threads u CTest-u | Provera raspodele, tri I/O režima, matrica, svih metoda, pilota i optimizatora. 20/20 testova |

[Izveštaj](../docs/TASK3_IZVESTAJ.md) i [zbirne metrike](figures/task3/summary.csv). Replikacije vremena koriste iste scenarije. Ova serija je odvojena od ranijih računara. Finalni eksperimenti nisu pokrenuti.

## 27.12.2026. — Task 4, smoke

Zajednički šablon `configs/hpc/hpc_profile_smoke.yaml` i profil smoke u `configs/hpc/final_campaign.json`. Lokalni koren `results/outputs/final_smoke_20261227_1520`. Po pokušaju je sačuvan poseban input.yaml. [Izveštaj](../docs/TASK4_SMOKE.md) i [tabele](figures/task4_smoke/).

| Datum | Konfiguracija ili korak | Pozivi | Metrika i komentar |
|---|---|---:|---|
| 27.12. | Release, CTest pre i posle dopuna | — | 20/20 oba puta, 55,27 s na bateriji i 23,84 s na napajanju |
| 27.12. | A_8_1_1 i A_8_4_1 | 16 | Blok 4,989 i 1,520 s |
| 27.12. | C_baseline, p = 1/4 i C_io, C_storage, C_static na 4 | 40 | Blok redom 5,896 / 1,993 / 2,049 / 1,593 / 1,479 s |
| 27.12. | D i E, prefiksi 6/8, 2 replikacije | 48 | Provera SE i RE. Varijansa između dve replikacije je nestabilna |
| 27.12. | H_train | 12 | Matrice za izbor redosleda |
| 27.12. | Priprema I, prva sesija | 0 | Prekid zbog dvosmislenog ključa attractions. Sačuvan events.jsonl |
| 27.12. | Nastavak I_3 i I_5, SD i CVaR95 | 0 | Iskorišćeno devet gotovih koraka. Zaključana 64 izbora |
| 27.12. | J_holdout | 12 | Nezavisna provera. Za pet međustanica razlika sredina −3.686,12 s |
| 27.12. | G_20_80 | 187 | Cilj pogodila 1 od 3 adaptivne i 3 od 3 fiksne metode |
| 27.12. | K_1_A, K_1_B i K_1_CDE | 140 | Po 28 poziva za pet kontrola. Adaptivni red preuzet iz G |
| 27.12. | B_4_1_1 i B_8_2_1 | 12 | Slaba efikasnost bloka 73,67% |
| 27.12. | F_reference | 16 | Sredina 3.018,57 s, SE 33,74 s |
| 27.12. | Ponovne analize bez simulacija | 0 | 21 korak proveren, ukupno 483 poziva. Poslednja sesija session_20261227_152713_615407 |

## 27.12.2026. — Task 4, minimal i standard

[Profili](../configs/hpc/final_campaign.json) koriste [YAML šablon](../configs/hpc/hpc_profile_smoke.yaml). Svaki pokušaj ima zaseban input.yaml i run.log u lokalnom direktorijumu kampanje. Datumi odgovaraju početku izvođenja. [Izveštaj](../docs/TASK4_IZVESTAJ.md) · [Završne tabele](figures/task4/)

| Datum | Profil i koraci | Pozivi | Metrika ili ishod |
|---|---|---:|---|
| 27.12. | minimal 153539, A / C | 1.092 / 420 | N = 28 na 22 niti, blok 6,81× i ukupno 3,89× |
| 27.12. | minimal D/E, G, K | 1.500 / 2.563 / 1.050 | Pilot 20, cilj 40 s, adaptivna antitetička 2/5 |
| 27.12. | minimal H/I, J | 280 / 280 | Za pet međustanica 2-opt i iscrpna daju istu rutu. Ukupno minimal 7.185 poziva u 65 koraka |
| 27.12. | standard 155535, A | nepotpuno | Prekid u A_112_1_1, uzrok nije zabeležen. Isključeno iz rezultata |
| 27.12. | standard 170339, A | 3.360 | 48 koraka, najbolji blok 8,03× za 28 i ukupno 5,59× za 112 |
| 27.12. | standard B | 636 | 18 koraka, efikasnost bloka na 22 niti 27,96% |
| 27.12. | standard C | 420 | 15 koraka, blok kraći 22,20% na 22 niti |
| 27.12. | standard D/E | 8.400 | 10 replikacija, N = 280, RE sredine 4,20 za antitetičku i 1,16 za stratifikovanu |
| 27.12. | standard F | 1.000 | Referentna sredina 3.068,58 s |
| 27.12. | standard G_20_30 | 6.200 | Adaptivni pogoci 5/5, 2/5, 2/5 za običnu, antitetičku i stratifikovanu redom |
| 27.12. | standard G_20_60 | 4.934 | Istim redom 3/5, 5/5, 2/5 |
| 27.12. | standard G_20_20 | 7.483 | Istim redom 0/5, 3/5, 2/5 |
| 27.12. | standard G_40_30 | 6.092 | Istim redom 3/5, 2/5, 1/5 |
| 27.12. | standard H_train, I_3 i I_5 | 280 | 64 izbora unapred sačuvana. SD i CVaR95 sa četiri težine |
| 27.12. | standard J_holdout | 280 | Uparena razlika −3.682,38 s za pet međustanica |
| 27.12. | standard K, 5 replikacija | 1.620 | 15 koraka, dodatne kontrole na ukupnom budžetu iz G. A prema C 8,90× |
| 27.12. | standard, ponovna analiza | 0 | 108 koraka, 40.705 poziva, reprodukovane tabele i 21 par PNG/SVG |

## Task 5 | Protokol dodatne provere pre merenja, 27.12.2026.

[Konfiguracija](../configs/hpc/task5_routes.yaml) zadržava model, sintetičke stope, pešački režim, korak 0,5 s i šest turista iz Taska 4. Preuzimamo tri već izabrana redosleda sa treninga za pet međustanica, CVaR95 i λ = 1. Bez nove optimizacije. Za svaki redosled 20 istih novih običnih 9D scenarija, ulaz 55001 i interni seedovi 5100001–5100020. Osam niti, dynamic 1. Ukupno 60 poziva.

Horizont 18.000 s ostavlja rezervu u odnosu na najdužu početnu turu na matricama treninga (oko 11.086 s), uključujući posete i kasniji polazak. Rok za vreme samog putovanja je 9.600 s (160 min), blizu sredine početne ture na treningu. To je zaseban prag za pet međustanica. Merimo prosek grupe bez poseta, opisnu SD preko scenarija, udeo iznad roka i završavanje. Svaki redosled upoređujemo sa zbirom po istim matricama iz početnog redosleda na tim seedovima. Ako tura ostane nedovršena, beležimo broj i ne dajemo bezuslovnu procenu trajanja ili kašnjenja za nepotpun uzorak. Bez procene repa iz 20 scenarija.

| Datum | Konfiguracija i lokalni izlaz | Ishod |
|---|---|---|
| 27.12. | Clean Release, build-task5-clean | CTest 20/20, 32,23 s. Sve tri provere realnih mapa uključene |
| 27.12. | task5_routes.yaml, task5_20261227_234714_483035, baseline | 20 scenarija, 120/120, sredina 9.903,90 s |
| 27.12. | Ista konfiguracija, exact | 20 scenarija, 120/120, sredina 6.105,29 s |
| 27.12. | Ista konfiguracija, nearest_neighbor | 20 scenarija, 120/120, sredina 9.127,34 s |
| 27.12. | integracija.yaml, integracija_20261227_234847_049 i integracija_20261227_235305_621 | Dva pokretanja, oba prošla. 8 scenarija po 1 i 4 niti, identične matrice i vremena turista. 4 nova para, po 24/24. Isti risk.csv, evaluation.csv i evaluation_risk.csv |
| 27.12. | stratified_smoke.yaml, stratified_smoke_20261227_235112_130 | Spoljna provera filtrirala je deo PowerShell tabele i prijavila grešku prikaza. Sačuvan izlaz. Provera ponovljena sa celom tabelom |
| 27.12. | stratified_smoke.yaml, stratified_smoke_20261227_235136_657 | 3 metode sa po 8 poziva na 4 niti. Pokretač prošao |
| 27.12. | adaptive_smoke.yaml, adaptive_smoke_20261227_235148_523 | Svih šest kombinacija završeno na 4 niti. Adaptivna antitetička promašila ε = 120 s, ostalih pet pogodilo |
| 27.12. | hpc_profile_smoke.yaml, hpc_smoke_20261227_235219_254518 | N = 4, 1/4 niti, isti kontrolni otisak, po jedno merenje bez zagrevanja |
| 27.12. | final_campaign.json, sva četiri plana i standard J | Samo planovi. Bez novih poziva. Standardna serija iz Taska 4 naknadno proverena iz lokalnih izlaza |

[Zbirna tabela validacije](figures/task5/summary.csv) · [Vremena po paru](figures/task5/paired.csv) · [Izveštaj](../docs/TASK5_IZVESTAJ.md)

## Završna kampanja i kontrola izdanja · 28.12.2026.

Extended je glavni ogled za HPC i uzorkovanje. Standard je prethodna faza, minimal i smoke su preliminarne provere. Redovi serija razlažu isto izvršavanje. Ne dodaju se ukupnom redu.

| Datum | Konfiguracija i serija | Koraci / pozivi simulatora | Metrika i komentar |
|---|---|---:|---|
| 28.12.2026. | [final_campaign.json](../configs/hpc/final_campaign.json), extended, [YAML šablon](../configs/hpc/hpc_profile_smoke.yaml) | 134 / 69.668 | 00:11:57–02:08:03 CET, 1 h 56 min 6 s, AC, 22 logička procesora. Status passed, 0 nezavršenih tura, 348 tokova. Plan najviše 87.896 poziva. |
| 28.12. | A, obično uzorkovanje, N = 28, 112, 280 | 72 / 10.080 | Ponavljanja 3, po osam konfiguracija niti. Na 22 niti blok 7,05×, 6,45× i 7,10×. Ceo ogled do 6,42× na 20 niti za N = 280. |
| 28.12. | B, N = 4p, tri ponavljanja | 18 / 636 | Pri p = 22 slaba efikasnost bloka 31,94%. |
| 28.12. | C, N = 28, tri ponavljanja, optimizovana kontrola iz A | 15 / 420 | Pri 22 niti blok kraći 11,36%, ceo ogled 3,34%. Sam direktan prenos sporiji. |
| 28.12. | D i analiza E, master 41001, tri metode, pet prefiksa | 1 / 16.800 | N = 280 × 20 replikacija po metodi. Parovi smanjuju varijansu sredine 79,37%, povećavaju varijansu CVaR95 6,94%. Stratifikacija povećava prvu 0,58%, smanjuje drugu 18,05%. |
| 28.12. | F, master 45003, nezavisna referenca | 1 / 2.000 | Sredina 3.062,23 s, SE 3,89 s. |
| 28.12. | G, master 42001–42006, šest profila, limit 280 | 6 / 37.552 | Po pet replikacija. Antitetički pilot 40, ε = 20 s, 5/5, 145,6 poziva uz pilot, vreme kraće 46,96%. Pilot 20 za isti cilj 3/5. |
| 28.12. | H / I / J, master 45001 i 45002 | 1 + 4 + 1 / 280 + 0 + 280 | Pretraga ponovo koristi H. Pet međustanica, 37 prema 120 evaluacija, 38,02% kraće na J. Matrice su iste kao u standard. |
| 28.12. | K, kontrole 43001–43005 | 15 / 1.620 | Osnovna jedna prema optimizovane 22 niti, računski deo običnog MC 9,91× za prosečno 64,8 poziva. Adaptivni rezultat preuzet iz G. |
| 28.12. | Ponovna obrada extended i [task5_routes.yaml](../configs/hpc/task5_routes.yaml) | 0 novih poziva | Ponovo izračunate analitičke tabele i zbirne tabele za 360 obilazaka iz sačuvanih podataka. |
| 28.12. | Release bez viewer-a, CTest i tests/run_comprehensive_validation.py | Provere koda | 20/20 i 227/227. Nema novih istraživačkih uzoraka. |
| 28.12. | [integracija.yaml](../configs/hpc/integracija.yaml), integracija_20261228_115529_494 | Kratka proba | CTest 20/20. Osam scenarija na 1 i 4 niti, 4,69 i 1,54 s. Dve provere rute po četiri scenarija, isti redosled i sredina 3.012,98 s, 0 nezavršenih turista. |

Izvor je `final_extended_20261228_001157/session_20261228_001157_729769`, commit `06fa899`. Manifest je u lokalnom index.json, a dnevnik u events.jsonl. [Tabele, plan i grafikoni](figures/extended/) · [Tumačenje](../docs/izvestaj.md). Prvih deset replikacija D ponavlja standard. Zasebna validacija 27.12. zadržava svoj prvobitni zapis.

**Preuzeti snimci** iz FineTech-dashboard.zip imaju seed 20261229 i [konfiguracije](../configs/dashboard/) low, normal, high, initial i nearest. Datumi nastanka pojedinačnih snimaka nisu izvedeni iz seeda. Dana 28.12. proverena je reprodukcija postojećih datoteka. Nisu pokretani novi ogledi za snimanje.
