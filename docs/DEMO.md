# FineTech · demonstracija za 29.12.2026. u 10.00

## [Interaktivni rezultati u pregledaču](https://tadicmilica400-jpg.github.io/finetech/)

Javna verzija radi bez pristupa privatnom repozitorijumu. Koristi zbirne tabele i histogram po intervalima. Na početnoj kartici klik na trajanje vodi do direktne validacije. U odeljku za rute linije povezuju ista mesta u dva redosleda. Prvi korak prezentacije je poređenje trajanja umesto snimka grada. Za lokalni pregled ove verzije otvoriti [index.html](../dashboard/rezultati/index.html) u raspakovanom projektu.

Za osvežavanje agregata iz obe pripremljene sesije služi `python tools/export_results_demo.py`. Komanda obnavlja samo `dashboard/rezultati/metrics.js`. Posle izmene podataka proveriti i zasebno objaviti sajt. Za proveru izvorne verzije bez mape koristiti `node tests/dashboard.cjs dashboard/rezultati/index.html` u [okruženju za testove](TASK7_IZVESTAJ.md). Ostatak vodiča odnosi se na punu lokalnu demonstraciju.

## Pre prezentacije

Raspakovati **ceo** FineTech-demo-offline.zip u jedan lokalni direktorijum. Otvoriti `index.html` u Chrome-u ili Edge-u. Ostaviti `media/` pored HTML-a zbog dva RVO2 snimka. Nisu potrebni internet, server, kompajler ni Python. Na razvojnom računaru iz korena projekta radi i `12_DASHBOARD.bat`.

Prebaciti prikaz na 1920 × 1080, zum 100%, proveriti **Extended** i početne kartice 6,42× / 79,37% / 38,35% / 69,17%. Ako piše 5,59×, odabran je Standard. Za početak pritisnuti **P**. Desna i leva strelica ili Page Down i Page Up menjaju korak. P ili Esc završava prezentaciju. Izvan prezentacije 1–6 otvara sekcije. U prikazu grada dugme pokreće i pauzira snimak. Vremenska linija bira trenutak, a „Početak” vraća na nulu.

## Četiri minuta izlaganja

| Korak | Vreme | Šta pokazati i reći |
|---|---:|---|
| 1. Grad | 35 s | Na snimku šest turista deli grad sa drugim učesnicima. Promeniti potražnju. Tačke između zapisa su interpolirane. Posete utiču na polazak, ali se trajanje posete oduzima. |
| 2. HPC | 35 s | N = 280, ceo ogled sa 154,07 na 23,99 s. Na 20 i 22 niti gotovo isto. Učitavanje mreže smanjuje ukupnu dobit. |
| 3. Varijansa | 35 s | Desno od nule je dobit. Parovi smanjuju varijansu procene sredine 79,37%, ali za CVaR95 ona raste 6,94%. |
| 4. Rizik | 25 s | Histogram koristi stvarna vremena kratke ture i težine scenarija. VaR je prag, CVaR je prosek najsporijih 5% mase. |
| 5. Pilot | 30 s | Cilj ±20 s i pilot 40 daju 5/5 pogodaka i 46,96% manje vremena. Klik na pilot 20 pokazuje 3/5. Pogađanje cilja nije garantovano. |
| 6. Mapa ruta | 35 s | Uporediti početnu i 2-opt rutu. Dobijamo 38,02% na matricama i 37 umesto 120 evaluacija. |
| 7. Puni simulator | 25 s | Tri kandidata na istih 20 novih scenarija. Razlika 63,31 min, odnosno 38,35%. Svih 360 obilazaka je završeno. |
| 8. Zaključak | 20 s | Razlikovati 6,42× za ceo ogled i 9,91× za računski deo. Preciznost i pretraga štede različite vrste rada. |

Ako ostane vremena, van prezentacije otvoriti „Uticaj rizika” i promeniti λ. Prikazane su samo ispitane vrednosti. U sekciji HPC birati jako ili slabo skaliranje. „Podaci” uz grafikon otvara tabelu. Prelazak između kampanja ponovo otvara izabranu sekciju sa podrazumevanim filterima. Direktna validacija je zajednički zaseban ogled.

## Obnova prikaza na razvojnom računaru

Pokretati komande iz korena projekta. Ova priprema ne izvršava simulaciju.

1. Potrebni su izvorni fajlovi iz `dashboard/src/`, fontovi iz `dashboard/fonts/` i lokalni snimci. Ako ih nema, iz prethodnog privatnog FineTech-dashboard.zip uzeti samo `dashboard/media/rvo2_krug.mp4`, `dashboard/media/rvo2_raskrsnica.mp4` i iz `dashboard/data/` fajlove `map.json`, `osm_areas.json` i pet `replay_*.json`. Izostaviti stari results.json i index.html koji koriste minimal. Ne raspakivati arhivu preko projekta.
2. Pod `results/outputs/` potrebne su sačuvane sesije `final_extended_20261228_001157/session_20261228_001157_729769` i `final_standard_20261227_170339/session_20261227_170339_651128` uz njihove nadređene foldere sa environment.json i D podacima na putanjama iz index.json. Za direktnu proveru koristi se `results/figures/task5/summary.csv`. Za obnovu iz pripremljenih sesija pokrenuti sledeće komande.

```powershell
python tools/build_dashboard.py
.\12_DASHBOARD.bat
```

Za druge lokacije navesti obe **sesije**, ne korene kampanja. Podrazumevane putanje su eksplicitne.

```powershell
python tools/build_dashboard.py --extended results/outputs/final_extended_20261228_001157/session_20261228_001157_729769 --standard results/outputs/final_standard_20261227_170339/session_20261227_170339_651128
```

Ako je lokalni `dashboard/data/results.json` već generisan za obe kampanje, dovoljan je `python tools/build_dashboard.py --page-only`. Pri nedostatku izvornih podataka koristiti gotov prenosivi paket. Histogram ne može da se obnovi iz same sredine. Mapa i snimci su lokalni. Skripta `python tools/prepare_dashboard_replay.py` namenjena je samo ponovnoj obradi ako već postoje originalni izlazi svih pet snimanja u `results/outputs/dashboard_<ime>/` i izvorna mreža. Prepisuje lokalne izvedene snimke. Za ovu predaju korišćeni su gotovi zapisi, bez novog snimanja.

Za obnovu završnih tabela i slika iz sačuvanih kampanja služi `python tools/release_tables.py` uz pakete iz requirements.txt. Ne menjati zamrznute podatke neposredno pred izlaganje. Za prenos se kopiraju samo završni HTML, direktorijum media, licenca fonta i ovo uputstvo. Zadržati oznaku © OpenStreetMap contributors, ODbL. Paket sa ugrađenom mapom služi lokalnoj demonstraciji i ne ulazi u Git.
