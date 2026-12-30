#pragma once

#include "belgrade_sim.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hpc {

// Meaning of each coordinate of the uniform vector. The order is part of the
// interface: a sampling method may stratify or mirror any coordinate.
enum Coordinate : std::size_t {
    kDemandLevel, kPedestrianIntensity, kCarIntensity, kBicycleIntensity,
    kPedestrianSpeed, kTouristSpeed, kCarSpeed, kBicycleSpeed, kVisitDuration,
    kDimensions
};
const std::array<std::string, kDimensions>& coordinate_names();

struct DemandLevel {
    std::string name;
    double probability;
    double multiplier; // of the arrival rates in the base config
};

// Lognormal factor with E[X] = 1 before truncation to [minimum, maximum].
struct FactorDistribution {
    double cv, minimum, maximum;
};

// Synthetic assumptions, not measurements (see docs/MONTE_CARLO.md).
struct ScenarioModel {
    std::vector<DemandLevel> levels{{"low", 0.25, 0.65}, {"normal", 0.50, 1.0}, {"high", 0.25, 1.6}};
    FactorDistribution pedestrian_intensity{0.20, 0.5, 2.0};
    FactorDistribution vehicle_intensity{0.15, 0.5, 2.0}; // cars and bicycles, drawn separately
    FactorDistribution walking_speed{0.05, 0.85, 1.15};   // pedestrians and tourists, drawn separately
    FactorDistribution vehicle_speed{0.05, 0.85, 1.15};
    FactorDistribution visit_duration{0.30, 0.5, 2.0};
};
void require_valid_model(const ScenarioModel& model);

struct ScenarioInputs {
    std::size_t level = 0; // index into ScenarioModel::levels
    double cars_per_minute = 0, bicycles_per_minute = 0, pedestrians_per_minute = 0;
    // Scenario-wide mean speeds. The simulator draws individual speeds around them.
    double car_speed_mps = 0, bicycle_speed_mps = 0, pedestrian_speed_mps = 0, tourist_speed_mps = 0;
    double visit_seconds = -1; // negative keeps the catalog durations
};

struct Scenario {
    int id = 0;
    std::uint64_t simulator_seed = 0; // arrivals, routes and individual speeds
    std::vector<double> uniforms;     // scenario inputs only
};

// Quantile functions: monotone in u and finite for u = 0 and u = 1.
double inverse_normal(double probability);
double sample_factor(double u, const FactorDistribution& distribution);

// Pure function of its arguments. u must have kDimensions values in [0, 1].
ScenarioInputs make_inputs(const std::vector<double>& u, const bg::BelgradeConfig& base,
                           const ScenarioModel& model);

// Applies the inputs to a copy of the base config, sets the seed and removes
// all output paths. Agent counts become a safe upper bound for the Poisson
// number of arrivals, so the rate and not the count determines the demand.
bg::BelgradeConfig make_config(const bg::BelgradeConfig& base, const ScenarioInputs& inputs,
                               std::uint64_t simulator_seed);

// Plain Monte Carlo scenarios. Scenario i depends only on input_seed and i, not
// on count or threads, so a longer run extends a shorter one.
// offset skips an already simulated prefix, retaining absolute scenario IDs and seeds.
std::vector<Scenario> plain_scenarios(int count, std::uint64_t input_seed, std::uint64_t first_simulator_seed,
                                      int offset = 0);

} // namespace hpc
