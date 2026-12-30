# Smart Belgrade — preostala ograničenja

Nema poznatih critical ili high softverskih defekata posle završne validacije.
Sledeće stavke su ograničenja/verifikacioni dug, ne skriveni test padovi.

## Medium — congestion-aware je offline

- Evidence: cena se učitava iz prethodnog `congestion_snapshots.csv` pre rute.
- Reprodukcija: promena gužve tokom tekuće simulacije ne menja već izabranu rutu.
- Preporuka: tek u budućoj fazi dodati jasno definisano online rerutiranje.
- HPC uticaj: eksperimenti moraju biti označeni kao offline snapshot eksperimenti.

## Medium — realna kalibracija nije izvršena

- Evidence: semaforski planovi i potražnja su sintetički.
- Reprodukcija: uporediti izlaz sa nezavisnim gradskim merenjima; takav dataset
  nije deo paketa.
- Preporuka: pribaviti stvarne signal planove i brojanja tokova.
- HPC uticaj: performansni eksperimenti su validni za model, ne kao predikcija
  realnog Beograda.

## Low — interaktivni GUI događaji nisu automatizovani

- Evidence: parser, preseti, YAML i runtime konfiguracije su automatski testirani,
  ali stvarni klikovi/prevlačenje Tk prozora nisu.
- Reprodukcija: otvoriti `PODESI_I_POKRENI.bat` i ručno proći kontrole.
- Preporuka: opciono dodati Windows UI automation ako GUI postane release-critical.
- HPC uticaj: nema; headless CLI je automatizovan.

## Low — edge ID je kanonski CSR indeks

- Evidence: `RoutePlan` i output metrike koriste deterministički indeks veze
  posle sortiranja grafa, ne `osm_way` niti nužno prvi CSV `id`.
- Reprodukcija: mali referentni graf mapira sirove redove na CSR redosled.
- Preporuka: u eksternim analizama koristiti output `edge_id` dosledno ili
  sačuvati eksplicitnu mapu ka OSM identifikatorima.
- HPC uticaj: nema unutar istog procesiranog grafa; važno pri spajanju datasetova.

## Low — C++ peak memory nije profilisan eksternim profilerom

- Evidence: izmereni su runtime i Python visualization peak (205,6 MB), ali ne
  zaseban C++ peak working set.
- Preporuka: u HPC fazi koristiti Windows Performance Recorder ili scheduler
  accounting na ciljnoj platformi.
- HPC uticaj: memorijski scaling tek treba kvantifikovati na ciljnom sistemu.
