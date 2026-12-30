#pragma once
#include "belgrade_sim.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace hpc {

// One intensity draw, then three arrival rates and three mean speeds.
// The simulator's internal seed is independent of these seven inputs.
using UniformInputs = std::array<double, 7>;
struct Scenario {
    int id;
    UniformInputs inputs;
    const char* demand;
    bg::BelgradeConfig config;
};

Scenario generate_scenario(const bg::BelgradeConfig& base, int id, const UniformInputs& u,
                           std::uint64_t internal_seed);
std::vector<Scenario> generate_batch(const bg::BelgradeConfig& base, int count,
                                     std::uint64_t input_seed, std::uint64_t first_internal_seed);
} // namespace hpc
