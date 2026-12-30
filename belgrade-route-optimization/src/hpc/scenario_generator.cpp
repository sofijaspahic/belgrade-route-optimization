#include "scenario_generator.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <limits>
#include <stdexcept>

namespace hpc {
namespace {

double normal_cdf(double x) { return 0.5 * std::erfc(-x / std::sqrt(2.0)); }

double probability_sum(const ScenarioModel& model) {
    double sum = 0;
    for (const auto& level : model.levels) sum += level.probability;
    return sum;
}

} // namespace

const std::array<std::string, kDimensions>& coordinate_names() {
    static const std::array<std::string, kDimensions> names{
        "u_demand_level", "u_pedestrian_intensity", "u_car_intensity", "u_bicycle_intensity",
        "u_pedestrian_speed", "u_tourist_speed", "u_car_speed", "u_bicycle_speed", "u_visit_duration"};
    return names;
}

void require_valid_model(const ScenarioModel& model) {
    if (model.levels.empty()) throw std::invalid_argument("at least one demand level is required");
    for (const auto& level : model.levels)
        if (level.name.empty() || !(level.probability >= 0) || !(level.multiplier > 0) ||
            !std::isfinite(level.multiplier))
            throw std::invalid_argument("invalid demand level '" + level.name + "'");
    if (!(std::abs(probability_sum(model) - 1) < 1e-9))
        throw std::invalid_argument("demand level probabilities must add up to 1");
    for (const auto* factor : {&model.pedestrian_intensity, &model.vehicle_intensity, &model.walking_speed,
                               &model.vehicle_speed, &model.visit_duration})
        if (!(factor->cv >= 0 && factor->cv <= 1) || !(factor->minimum > 0 && factor->minimum <= 1) ||
            !(factor->maximum >= 1 && std::isfinite(factor->maximum)))
            throw std::invalid_argument("a factor needs cv in [0, 1] and 0 < min <= 1 <= max");
}

double inverse_normal(double probability) {
    if (!(probability > 0 && probability < 1)) throw std::invalid_argument("probability must be in (0, 1)");
    // Bisection on the CDF: slower than a rational approximation, but it needs
    // no tables and its cost is negligible next to a simulation.
    double low = -9, high = 9;
    for (int i = 0; i < 64; ++i) {
        const double middle = 0.5 * (low + high);
        (normal_cdf(middle) < probability ? low : high) = middle;
    }
    return 0.5 * (low + high);
}

double sample_factor(double u, const FactorDistribution& distribution) {
    if (!(u >= 0 && u <= 1)) throw std::invalid_argument("uniform numbers must be in [0, 1]");
    if (distribution.cv == 0) return 1;
    const double sigma = std::sqrt(std::log1p(distribution.cv * distribution.cv));
    const double mu = -0.5 * sigma * sigma;
    // Truncation by rescaling u: no mass piles up at the bounds, unlike clamping.
    const double low = normal_cdf((std::log(distribution.minimum) - mu) / sigma);
    const double high = normal_cdf((std::log(distribution.maximum) - mu) / sigma);
    const double p = low + u * (high - low);
    if (p <= 0) return distribution.minimum;
    if (p >= 1) return distribution.maximum;
    return std::clamp(std::exp(mu + sigma * inverse_normal(p)), distribution.minimum, distribution.maximum);
}

ScenarioInputs make_inputs(const std::vector<double>& u, const bg::BelgradeConfig& base,
                           const ScenarioModel& model) {
    if (u.size() != kDimensions)
        throw std::invalid_argument("expected " + std::to_string(kDimensions) + " uniform numbers");
    for (const double value : u)
        if (!(value >= 0 && value <= 1)) throw std::invalid_argument("uniform numbers must be in [0, 1]");

    ScenarioInputs inputs;
    double cumulative = 0;
    for (std::size_t i = 0; i < model.levels.size(); ++i) {
        if (model.levels[i].probability <= 0) continue;
        inputs.level = i; // the last possible level also takes u = 1 and rounding
        cumulative += model.levels[i].probability;
        if (u[kDemandLevel] < cumulative) break;
    }
    // The common level correlates the modes; the factors are independent.
    const double demand = base.demand_multiplier * model.levels[inputs.level].multiplier;
    const double minutes = base.steps * base.dt / 60;
    const auto rate = [&](std::size_t mode, int agents) {
        if (agents == 0) return 0.0;
        const double configured = base.arrival_rates_per_minute[mode];
        return configured > 0 ? configured : agents / minutes; // same default as the simulator
    };
    inputs.cars_per_minute = rate(0, base.cars) * demand * sample_factor(u[kCarIntensity], model.vehicle_intensity);
    inputs.bicycles_per_minute =
        rate(1, base.bicycles) * demand * sample_factor(u[kBicycleIntensity], model.vehicle_intensity);
    inputs.pedestrians_per_minute =
        rate(2, base.pedestrians) * demand * sample_factor(u[kPedestrianIntensity], model.pedestrian_intensity);

    const auto speed = [&](std::size_t mode, Coordinate coordinate, const FactorDistribution& factor) {
        const auto& limits = base.speeds[mode];
        return std::clamp(limits.mean_mps * sample_factor(u[coordinate], factor), limits.minimum_mps,
                          limits.maximum_mps);
    };
    inputs.car_speed_mps = speed(0, kCarSpeed, model.vehicle_speed);
    inputs.bicycle_speed_mps = speed(1, kBicycleSpeed, model.vehicle_speed);
    inputs.pedestrian_speed_mps = speed(2, kPedestrianSpeed, model.walking_speed);
    inputs.tourist_speed_mps = speed(3, kTouristSpeed, model.walking_speed);
    const double visit = base.tourist_itinerary.default_visit_seconds;
    inputs.visit_seconds = visit < 0 ? visit : visit * sample_factor(u[kVisitDuration], model.visit_duration);
    return inputs;
}

bg::BelgradeConfig make_config(const bg::BelgradeConfig& base, const ScenarioInputs& inputs,
                               std::uint64_t simulator_seed) {
    bg::BelgradeConfig config = base;
    config.seed = simulator_seed;
    // The simulator multiplies all rates, tourists included, by this number.
    // The level is already in the rates, so only the tourist rate keeps the base value.
    config.demand_multiplier = 1;
    config.arrival_rates_per_minute = {{inputs.cars_per_minute, inputs.bicycles_per_minute,
        inputs.pedestrians_per_minute, base.arrival_rates_per_minute[3] * base.demand_multiplier}};

    // The simulator creates a fixed number of agents with exponential gaps. With
    // the count well above the expected value the number that arrives before the
    // end is Poisson(rate * duration); six deviations are practically never exceeded.
    const double minutes = base.steps * base.dt / 60;
    const auto capacity = [&](double rate) {
        const double expected = rate * minutes;
        return rate > 0 ? static_cast<int>(std::ceil(expected + 6 * std::sqrt(expected))) + 10 : 0;
    };
    config.cars = capacity(inputs.cars_per_minute);
    config.bicycles = capacity(inputs.bicycles_per_minute);
    config.pedestrians = capacity(inputs.pedestrians_per_minute);

    config.speeds[0].mean_mps = inputs.car_speed_mps;
    config.speeds[1].mean_mps = inputs.bicycle_speed_mps;
    config.speeds[2].mean_mps = inputs.pedestrian_speed_mps;
    config.speeds[3].mean_mps = inputs.tourist_speed_mps;
    config.tourist_itinerary.walking_speed_mps = inputs.tourist_speed_mps;
    config.tourist_itinerary.default_visit_seconds = inputs.visit_seconds;

    config.csv_path.clear();
    config.edge_metrics_path.clear();
    config.population_metrics_path.clear();
    config.tourist_metrics_path.clear();
    config.congestion_snapshots_path.clear();
    config.keep_snapshots_in_memory = false;
    config.collect_delays = true;
    return config;
}

std::vector<Scenario> plain_scenarios(int count, std::uint64_t input_seed, std::uint64_t first_simulator_seed,
                                      int offset) {
    if (count < 1) throw std::invalid_argument("at least one scenario is required");
    if (offset < 0 || offset > std::numeric_limits<int>::max() - count ||
        first_simulator_seed > std::numeric_limits<std::uint64_t>::max() - (offset + count - 1))
        throw std::invalid_argument("invalid scenario ID or seed range");
    std::vector<Scenario> scenarios(static_cast<std::size_t>(count));
    for (int i = offset; i < offset + count; ++i) {
        // One engine per scenario. seed_seq and mt19937_64 are fully specified,
        // so the numbers are the same on every compiler.
        std::seed_seq sequence{static_cast<std::uint32_t>(input_seed), static_cast<std::uint32_t>(input_seed >> 32),
                               static_cast<std::uint32_t>(i)};
        std::mt19937_64 engine(sequence);
        auto& scenario = scenarios[static_cast<std::size_t>(i - offset)];
        scenario.id = i;
        scenario.simulator_seed = first_simulator_seed + static_cast<std::uint64_t>(i);
        for (std::size_t k = 0; k < kDimensions; ++k)
            scenario.uniforms.push_back(static_cast<double>(engine() >> 11) * (1.0 / 9007199254740992.0));
    }
    return scenarios;
}

} // namespace hpc
