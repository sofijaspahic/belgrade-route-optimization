RVO2 2.0.3 je vendorizovan u `third_party/RVO2` radi ponovljivog Windows builda.
Izvorni projekat se održava na https://github.com/snape/RVO2 i koristi
Apache-2.0 licencu. Dve OpenMP petlje koriste signed brojač zbog MSVC C3016.

Ako vendorizovani direktorijum nedostaje, `START_WINDOWS.ps1` može da kopira
lokalnu RVO2 instalaciju iz korisnikovog `Downloads` direktorijuma.
