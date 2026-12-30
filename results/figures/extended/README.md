# Extended · kako čitati priloge

Sesija `final_extended_20261228_001157/session_20261228_001157_729769` od 28.12.2026. je glavni izvor. [Plan](plan.csv) daje gornje granice, [kontrola](checks.json) daje izvršene pozive. Tabele čuvaju decimalnu tačku i punu preciznost. [Izveštaj](../../../docs/izvestaj.md) daje definicije, granice vremena i zaokružene nalaze.

| Serija i tabela | Grafikoni u [plots](plots/) i tumačenje |
|---|---|
| A, B, C · [scaling](scaling.csv), [network](network.csv) | strong za N = 28, 112, 280 prikazuje vreme, ubrzanje, efikasnost i protok. Tri merenja po tački. Udeo mreže u ukupnom vremenu opada sa N. weak održava četiri scenarija po niti. ablation i phases razdvajaju implementaciju i faze rada. |
| D, E, F · [efficiency](efficiency.csv), [variance](variance.csv), [reference](reference.csv) | mean_s_average, mean_s_empirical_variance, cvar95_s_empirical_variance i precision_cost prate procene, rasipanje i cenu preciznosti. [variance_reduction](plots/variance_reduction.png) uključuje i kašnjenje. Negativne vrednosti označavaju pogoršanje. |
| G · [adaptive](adaptive.csv) | G_pilot_cilj i adaptive_tradeoff prikazuju budžet i cilj u sekundama. Uštede tumačiti uz broj pogodaka. |
| H, I, J · [route_scores](route_scores.csv) | routes i risk za tri i pet međustanica prikazuju izbor na treningu i izdvojenu proveru. Te matrice se ponavljaju u standard. [Puni simulator](../task5/summary.csv) je poseban ogled. |
| K · [combined](combined.csv) | combined koristi promenljive budžete sa prosekom 64,8 poziva. Odnos A/C u ovoj tabeli poredi računski deo osnovnog serijskog i optimizovanog paralelnog običnog MC. |

Datoteke network i variance sadrže i redove označene standard za poređenje sa prethodnom fazom. Udeo mreže je medijana odnosa u pojedinačnim ponavljanjima. U variance je korišćen imenilac R − 1. Za tabele i 26 parova PNG/SVG pokrenuti [release_tables.py](../../../tools/release_tables.py) uz sačuvane sesije. Protokol je u [uputstvu](../../../docs/DEMO.md).
