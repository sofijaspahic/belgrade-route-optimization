# Smart Belgrade — bug report

## SB-001 — stale trajectories u headless režimu

- Severity: Medium
- Component: CLI / output lifecycle
- Status: Fixed
- Otkriven testom: `G-020`

### Reprodukcija

1. Pokrenuti scenario sa trajectory izlazom.
2. Ponoviti isti scenario sa `--headless` i istim output direktorijumom.
3. Pre ispravke je stari `trajectories.csv` ostajao na disku.

### Očekivano

Headless rezultat nema trajectory artifact i ne može se pomešati sa starim
pokretanjem.

### Stvarno ponašanje pre ispravke

Simulator nije pisao novi fajl, ali je stari fajl ostajao i izgledao kao važeći
rezultat poslednjeg pokretanja.

### Root cause

Opcija `--headless` je samo praznila `BelgradeConfig::csv_path`; lifecycle
prethodnog artefakta nije obrađen.

### Izmena

`src/sim/main.cpp` sada uklanja samo tačno konfigurisani trajectory fajl pre
pražnjenja putanje. Greška pri uklanjanju daje čitljivu runtime grešku.

### Regresiona potvrda

`G-020` kreira stale fajl, pokreće pravi `crowdless.exe --headless` i potvrđuje
da fajl više ne postoji. PASS u završnom 213/213 izvršavanju.

## Napomena o prvom test izvršavanju

Prvi novi suite je prijavio 40 routing FAIL i 2 harness ERROR. Routing padovi
nisu bili produkcioni defekti: početni nezavisni oracle je mešao sirove ID-jeve
redova iz `roads.csv` sa determinističkim CSR indeksima koje koristi javni
routing API. Oracle je korigovan da nezavisno sortira graf istim dokumentovanim
kanonskim redosledom; zatim je A* upoređen sa nezavisnim Dijkstra rezultatom.
Dva ERROR-a bila su greške test harness-a (nepostojeća `speed` kolona u
intersection CSV-u i dupliran Python argument). Ne računaju se kao simulator
defekti i nisu skriveni: početni rezultati su opisani u audit toku.

Nijedan drugi potvrđeni simulator defekt nije pronađen u završnom suite-u.
