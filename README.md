# FineTech · Tourist Route Optimization in Belgrade

**How long does a sightseeing tour take when crowds keep changing, and in what order should you visit the sights?**

FineTech is a student research project from the Palace of Science in Belgrade. It combines a city simulator (CrowdLess Belgrade), Monte Carlo estimation and route optimization, and uses parallel computing to speed up the simulations.

### [▶ Open the interactive demo](https://tadicmilica400-jpg.github.io/finetech/)

No installation or sign-in needed. The demo is in Serbian.

## My contribution

I worked on **route optimization**: choosing the order in which a tourist visits a set of attractions, with a fixed start and end point.

- **Model:** formulated the visiting order as an optimization problem on a directed graph, where the travel time from A to B can differ from B to A
- **Exhaustive search:** checks every possible order and serves as the reference solution
- **Nearest neighbor:** builds a good route quickly, one stop at a time
- **2-opt:** improves that route by reversing parts of it while the result keeps getting better
- **Evaluation:** compared the algorithms by route quality and number of route evaluations

A route is scored across many simulated scenarios, using both its average travel time and its risk of long delays:

`J(R) = E[T] + λ · Risk(T)`, where risk is the standard deviation or CVaR95

## Results

Results for a tour with five intermediate stops:

| | Result |
|---|---|
| 2-opt compared with exhaustive search | same route, with 37 evaluations instead of 120 |
| Travel time in the full simulator | about 102 min, compared with 165 min for the initial order |
| Improvement in new scenarios | about 38% shorter |

Travel times exclude time spent at the attractions. These are team results: the simulator, the scenarios and the final experiments were built together with my teammates.

**Limitations:** demand and walking speeds are synthetic, so the model does not predict real travel times. The 2-opt result applies to the tested tour; the algorithm does not guarantee the best route in general.

## Technologies

C++17 · OpenMP · Python · CMake · OpenStreetMap

## Team

- **Sofija Spahić:** route model, exhaustive search, nearest neighbor, 2-opt and their evaluation
- **Nina Kaljević:** simulation model, scenario generator, basic Monte Carlo and initial OpenMP parallelization
- **Milica Tadić:** advanced sampling, risk estimation, performance optimization, integration and experiments

## Mentors

Prof. Dr. Miloš Cvetanović, Janko Tufegdžić and Matija Dodović, [Palace of Science · Student Research](https://github.com/PalaceOfScienceResearch)

## Source code

This is a copy of the team project, published with the team's consent. My part is in [`src/hpc`](src/hpc/), mainly `tsp.cpp`, `optimizer.cpp` and `optimize_route.cpp`, with tests in [`tests/test_optimizer.cpp`](tests/test_optimizer.cpp).

- [Full project README, with setup instructions (in Serbian)](README_SR.md)
- [Optimization methods (in Serbian)](docs/OPTIMIZACIJA.md)
- [Third-party notices](THIRD_PARTY_NOTICES.md)

The map data needed to run the full simulation is not included.

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), ODbL.
