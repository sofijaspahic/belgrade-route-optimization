#include "monte_carlo.hpp"
#include "attraction_matrix.hpp"
#include <chrono>
#include <stdexcept>

namespace hpc {
ScenarioResult run_iteration(const bg::BelgradeNetwork& network, const Scenario& scenario,
                             const std::filesystem::path& folder, bool save_snapshots) {
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    const auto start = Clock::now();
    auto cfg = scenario.config;
    cfg.csv_path.clear();
    cfg.population_metrics_path.clear();
    cfg.tourist_metrics_path.clear();
    cfg.edge_metrics_path.clear();
    cfg.congestion_snapshots_path.clear();
    cfg.keep_snapshots_in_memory = false;
    cfg.collect_delays = true;
    if (save_snapshots)
        cfg.congestion_snapshots_path = (folder / "runs" / cfg.scenario_name / "congestion_snapshots.csv").string();
    auto simulated = bg::run_belgrade(network, cfg);
    if (!simulated.safe()) throw std::runtime_error("safety violation in " + cfg.scenario_name);
    const auto simulation_end = Clock::now();

    bg::RouteRequest request;
    request.mode = bg::Mode::Pedestrian;
    request.walking_speed_mps = cfg.speeds[3].mean_mps;
    request.preference = bg::RoutePreference::CongestionAwareTime;
    request.closed_edges = cfg.closed_edges;
    request.observed_delays = std::move(simulated.observed_delays[2]);
    if (request.observed_delays.empty()) throw std::runtime_error("no walking observations");
    const auto matrix = folder / "matrices" / ("seed_" + std::to_string(cfg.seed) + ".csv");
    bg::write_attraction_matrix(network, request, cfg.attractions_path, matrix);
    const auto end = Clock::now();
    const int observed = static_cast<int>(request.observed_delays.size());
    return {scenario.id, cfg.seed, matrix, Seconds(end - start).count(), observed,
            Seconds(simulation_end - start).count(), Seconds(end - simulation_end).count(),
            std::move(request.observed_delays)};
}

std::unordered_map<int, bg::EdgeDelayObservation> pool_delays(const std::vector<ScenarioResult>& results) {
    std::unordered_map<int, bg::EdgeDelayObservation> pooled;
    for (const auto& result : results)
        for (const auto& [edge, delay] : result.observed_delays) {
            auto& sum = pooled[edge];
            sum.mean_delay_seconds += delay.mean_delay_seconds * delay.samples;
            sum.samples += delay.samples;
        }
    for (auto& item : pooled) item.second.mean_delay_seconds /= item.second.samples;
    return pooled;
}
} // namespace hpc
