#pragma once
#include "scenario_generator.hpp"
#include "optimizer.hpp"
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace hpc {
struct ScenarioResult {
    int id;
    std::uint64_t seed;
    std::filesystem::path matrix_path;
    double seconds;
    int observed_edges;
    double simulation_seconds;
    double matrix_seconds;
    std::unordered_map<int, bg::EdgeDelayObservation> observed_delays;
};
ScenarioResult run_iteration(const bg::BelgradeNetwork& network, const Scenario& scenario,
                             const std::filesystem::path& folder, bool save_snapshots = false);
// Pools the traversals of all scenarios: mean delay weighted by sample count.
std::unordered_map<int, bg::EdgeDelayObservation> pool_delays(const std::vector<ScenarioResult>& results);
} // namespace hpc
