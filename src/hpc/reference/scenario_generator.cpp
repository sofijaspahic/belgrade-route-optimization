#include "scenario_generator.hpp"
#include <cmath>
#include <random>
#include <stdexcept>

namespace hpc {
Scenario generate_scenario(const bg::BelgradeConfig& base, int id, const UniformInputs& u,
                           std::uint64_t internal_seed) {
    for (double value : u)
        if (!(value >= 0 && value <= 1)) throw std::invalid_argument("expected inputs in [0,1]");
    if (id < 0 || base.population_mode != bg::PopulationMode::Dynamic)
        throw std::invalid_argument("expected a nonnegative ID and dynamic population");

    const int level = u[0] < 0.5 ? 0 : u[0] < 0.8 ? 1 : 2;
    constexpr const char* labels[] = {"low", "medium", "high"};
    constexpr double intensity[] = {0.65, 1.0, 1.6};
    Scenario result{id, u, labels[level], base};
    auto& cfg = result.config;
    cfg.seed = internal_seed;
    cfg.scenario_name = "mc_" + std::to_string(id);
    cfg.demand_multiplier = 1;
    for (int i = 0; i < 3; ++i) {
        const double rate = base.arrival_rates_per_minute[i];
        if (!std::isfinite(rate) || rate <= 0)
            throw std::invalid_argument("positive baseline arrival rates required");
        cfg.arrival_rates_per_minute[i] = rate * intensity[level] * (0.9 + 0.2 * u[1 + i]);
        auto& speed = cfg.speeds[i];
        speed.mean_mps *= 0.9 + 0.2 * u[4 + i];
        if (speed.mean_mps < speed.minimum_mps || speed.mean_mps > speed.maximum_mps)
            throw std::invalid_argument("sampled speed outside configured bounds");
    }
    return result;
}

std::vector<Scenario> generate_batch(const bg::BelgradeConfig& base, int count,
                                     std::uint64_t input_seed, std::uint64_t first_internal_seed) {
    if (count < 1 || first_internal_seed > UINT64_MAX - (count - 1))
        throw std::invalid_argument("invalid batch size or seed range");
    std::mt19937_64 rng(input_seed);
    std::vector<Scenario> batch;
    for (int i = 0; i < count; ++i) {
        UniformInputs inputs;
        for (double& v : inputs) v = static_cast<double>(rng() >> 11) * 0x1.0p-53;
        batch.push_back(generate_scenario(base, i, inputs, first_internal_seed + i));
    }
    return batch;
}
} // namespace hpc
