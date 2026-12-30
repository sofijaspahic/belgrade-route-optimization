# CLAUDE.md

Isti fajl važi za sve timove. Ne menjati strukturu, samo popuniti sekciju „Projekat“.

## Projekat

- **Tim:** FineTech
- **Tema:** Pametni Beograd: Simulacija urbanog saobraćaja i optimizacija turističkih ruta primenom HPC tehnologija
- **Članovi:** Nina Kaljević, Sofija Spahić i Milica Tadić
- **Podaci (naziv + link):** [OpenStreetMap – ulična i pešačka mreža Beograda](https://www.openstreetmap.org/copyright), preko [Overpass API-ja](https://overpass-api.de/) ili [Geofabrik izvoda za Srbiju](https://download.geofabrik.de/europe/serbia.html). Katalog znamenitosti i uputstvo za pripremu podataka opisani su u [docs/PODACI.md](docs/PODACI.md).

## Struktura

```
data/                 NE ide na GitHub
  raw/                originalni podaci, ne menjaju se
  processed/          obrađeni podaci (generišu se skriptom iz src/)
  README.md           odakle i kako se preuzimaju podaci

src/                  sav kod (priprema podataka, modeli, evaluacija)
configs/              jedan YAML po eksperimentu
notebooks/            istraživanje i vizualizacije (kod se poziva iz src/)
models/               istrenirani modeli i težine, NE ide na GitHub

results/
  eksperimenti.md     tabela svih pokretanja: datum, config, metrika, komentar
  figures/            grafici i slike za izveštaj
  outputs/            sirovi izlazi modela (predikcije, logovi), NE ide na GitHub

docs/
  dnevnik.md          unos posle svakog radnog termina
  izvestaj.md         završni izveštaj, piše se postepeno

tests/                testovi
README.md             opis projekta, pokretanje, glavni rezultati
requirements.txt      paketi sa verzijama
```

## Pravila

- `data/`, `models/`, `results/outputs/` i `.env` ne idu na GitHub.
- Kod ide u `src/`, ne samo u notebook.
- Svaki eksperiment: config u `configs/` + red u `results/eksperimenti.md`.
- Seed je fiksiran, da bi rezultati mogli da se ponove.
- Posle svakog termina: kratak unos u `docs/dnevnik.md` (urađeno, problemi, sledeće).
- Rad ide kroz grane i pull request-ove, `main` uvek radi.
