# Provera pravilnika FineTech · 28.12.2026.

Pregled se odnosi na [AGENTS.md](../AGENTS.md) i pripremljenu granu `integration/final-release`. U odeljku Projekat promenjena je putanja do uputstva. Ostala pravila su ostala neizmenjena.

| Stavka | Stanje | Provera ili ograničenje |
|---|---|---|
| Tim, tema i članovi | Popunjeno | FineTech, pun naziv i tri članice u odeljku Projekat i [izveštaju](izvestaj.md). |
| Izvor i licenca | Popunjeno | OpenStreetMap, Overpass i Geofabrik u pravilniku. [Uputstvo](PODACI.md) opisuje lokalne ulaze i katalog. |
| data/raw, data/processed i data/README.md | Lokalno | Postojeći simulator čita lokalne direktorijume po području. Izvorne mape nisu menjane. Lokalno ostaje data/README.md. U Git ide samo tekst u docs/PODACI.md. Za sve testove u novoj kopiji potreban je timski snimak mreže. |
| src i organizacija koda | Provereno | [Simulator](../src/belgrade/), [HPC i izbor ruta](../src/hpc/), [priprema](../src/prepare_data.py). Postojeći alati za analizu u tools, izdvojeni web izvori u dashboard/src. |
| configs i YAML po eksperimentu | Evidentirano odstupanje u organizaciji | [YAML šablon](../configs/hpc/hpc_profile_smoke.yaml) i [JSON plan](../configs/hpc/final_campaign.json) generišu pojedinačne lokalne konfiguracije. I koristi matrice H i argumente optimizatora. Nisu dodate stotine kopija šablona. [Direktna validacija](../configs/hpc/task5_routes.yaml) i [snimci](../configs/dashboard/) imaju svoje konfiguracije. |
| notebooks | Nije potrebno | Proračuni su u izvornim modulima i skriptama. Nema algoritma dostupnog samo iz beležnice. |
| models i .env | Izostavljeno | Nema treniranih težina ni tajni potrebnih za ovaj projekat. Putanje su ignorisane. |
| results/eksperimenti.md | Dopunjeno | [Evidencija](../results/eksperimenti.md) sadrži trajanje, konfiguracije, pozive, ishode i provere po sesiji ili seriji. Izvorni manifest pojedinačnih izvršavanja ostaje lokalno. Datumi nastanka ranije dobijenih snimaka nisu pretpostavljeni. |
| results/figures | Provereno | [Extended](../results/figures/extended/) ima obrađene tabele i 26 grafikona u PNG i SVG. Prethodne faze ostaju izdvojene. |
| results/outputs i zaštita ulaza | Isključeno iz izdanja | Git izostavlja lokalne ulaze, logove, snimke, pripremljeni JSON, video i generisani HTML. Izvorni HTML šabloni nemaju ugrađenu mapu. Prenosivi paket je samo za lokalno izlaganje. |
| Fiksirani seedovi | Provereno | [Metodologija i poreklo uzoraka](izvestaj.md) navode tokove i preklapanja. Upoređeni su scenario ID, seedovi, koordinate i ishodi. |
| docs/dnevnik.md | Dopunjeno | [Dnevnik](dnevnik.md) beleži kampanju, proveru, problem sa snimkom i sledeći korak. Nema dopisivanja pretpostavljenih istorijskih termina. |
| docs/izvestaj.md | Završeno | [Akademski izveštaj](izvestaj.md), literatura i prilozi. Stariji izveštaj o simulatoru je sačuvan. |
| tests | Provereno | [Testovi](../tests/), 20 CTest slučajeva sa lokalnim podacima, 227 zasebnih provera i [test prikaza](../tests/dashboard.cjs). |
| README.md | Dopunjeno | [Pokretanje, doprinosi, rezultati i ograničenja](../README.md). |
| requirements.txt | Fiksirano | [Paketi](../requirements.txt) prema lokalnom Python okruženju. Za rad gotovog prikaza potreban je samo pregledač. Opcioni razvojni test pregledača koristi Node i Playwright Core. |
| Grane, PR i main | Čeka odobrenje | Provereni su vrhovi grana i PR reference. [Nacrt PR-a](PR_FINAL.md) je lokalan. Main na 81ed36d sadrži početnu strukturu bez integrisanog programa, pa se na njemu ne može potvrditi funkcionalnost izdanja. Testirana je integraciona grana. |
