#pragma once
#include "scenario_generator.hpp"
#include "risk_metrics.hpp"
#include <random>
#include <stdexcept>
#include <limits>
#include <cmath>

namespace hpc {
struct Draw {
    UniformInputs inputs;
    std::uint64_t seed;
};
inline Draw draw(std::mt19937_64& rng, std::uint64_t seed) {
    Draw d{{}, seed};
    for (auto& u : d.inputs) u = static_cast<double>(rng() >> 11) * 0x1.0p-53;
    return d;
}
inline Draw opposite(Draw d, std::uint64_t seed) {
    for (double& u : d.inputs) u = 1 - u;
    d.seed = seed;
    return d;
}
} // namespace hpc
#include "../pair_correlation.hpp"
