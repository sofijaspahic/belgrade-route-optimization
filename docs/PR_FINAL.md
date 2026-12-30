# Nacrt PR-a · FineTech — simulacija Beograda, paralelna procena rizika i izbor ruta

Predloženi smer je `integration/final-release` → `main`. Dokument je lokalni nacrt za pregled.

## Šta se integriše

- C++17 simulator sa OSM mrežom, devetodimenzionalni generator, OpenMP, običan, antitetički i stratifikovani MC i odvojeni adaptivni pilot.
- Matrice vremena putovanja, analiza kašnjenja, VaR95 i CVaR95, potpuna pretraga, najbliži sused i 2-opt.
- Obrađeni rezultati extended, prethodne kampanje, nezavisna validacija ruta i [završni izveštaj](izvestaj.md).
- Izvori postojećeg dashboarda prilagođeni za dve kampanje, više prikaza rizika i odvojenu direktnu validaciju. [Uputstvo](DEMO.md) opisuje privatne lokalne resurse.

## Nalazi za pregled

Extended ima 69.668 poziva u 134 koraka. Ubrzanje celog ogleda dostiže 6,42× pri N = 280 na 20 niti. Kombinovano ubrzanje računskog dela iznosi 9,91× u zasebnom poređenju. Parovi smanjuju varijansu procene sredine 79,37%, ali je za CVaR95 povećavaju 6,94%. Pilot 40 uz ε = 20 s za parove dostiže cilj u 5/5 pokušaja, uz 46,96% manje vremena.

Kod pet međustanica 2-opt daje isti redosled kao iscrpna pretraga sa 37 prema 120 evaluacija. Na izdvojenim matricama trajanje je kraće 38,02%. U zasebnom direktnom ogledu tri redosleda na 20 uparenih scenarija završeno je 360/360 obilazaka. Ušteda je 63,31 min (38,35%).

## Provere i granice

- Čist Release bez opcionog viewer-a, CTest 20/20, dodatna validacija 227/227 i kratka integracija sa lokalnim mapama.
- Ponovljena analiza postojećih izlaza, kontrola preklapanja, poređenje zbirnih tabela, provera prikaza u Chrome-u bez mreže na 1920 × 1080.
- Standard i extended dele prvih deset replikacija i matrice. Model nema terensku kalibraciju. Puni simulator ne potvrđuje globalni optimum. Za detalje pogledati [tehnički pregled](TASK7_IZVESTAJ.md).
- Mape, modeli, logovi, pripremljeni HTML i snimci ostaju lokalni. Izvorni kod sam ne sadrži podatke potrebne za sve testove.

Prilikom pregleda sačuvati istoriju pojedinačnih commitova. Ovaj nacrt ne kreira PR i ne menja main.
