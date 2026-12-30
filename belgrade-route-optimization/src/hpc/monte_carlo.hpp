#pragma once

#include "scenario_generator.hpp"
#include "parallel_runner.hpp"
#include "stochastic_objective.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace cm { class YamlNode; }

namespace hpc {
enum class MatrixIO { Legacy, Export, Memory };

struct Experiment {
    std::string name;
    bg::BelgradeConfig base;
    ScenarioModel model;
    Schedule schedule;
    MatrixIO io = MatrixIO::Legacy;
};

// Reads the simulator sections in the same way as `crowdless belgrade`, plus
// the optional monte_carlo.distributions section.
Experiment load_experiment(const cm::YamlNode& config, const std::filesystem::path& root);

struct RunOptions {
    std::filesystem::path folder;  // matrices/seed_<seed>.csv unless MatrixIO::Memory
    bool save_snapshots = false;   // also snapshots/seed_<seed>/congestion_snapshots.csv
    bool keep_tourists = false;
};

struct ScenarioTiming {
    double preparation = 0, initialization = 0, simulation = 0, delays = 0, occupancy = 0, crowd = 0;
    double template_routes = 0, matrix = 0, matrix_routes = 0, write = 0, read = 0;
};

struct ScenarioResult {
    ScenarioTiming timing;
    int thread_id = 0, team_size = 1;
    int id = 0;
    std::uint64_t seed = 0;
    std::vector<double> uniforms;
    ScenarioInputs inputs;
    // seconds[a][b] from places[a] to places[b]; +infinity marks no route. The
    // order of places is that of the catalog, the same in every scenario.
    std::vector<std::string> places;
    TravelTimeMatrix seconds;
    int missing = 0;
    double runtime_seconds = 0;
    std::filesystem::path matrix_path;
    // Tourists who walked the itinerary in the simulator.
    int tourists = 0, completed_tourists = 0;
    double tourist_travel_seconds = 0; // mean over completed tourists, without visits
    std::vector<bg::TouristAgentRecord> records;
};

// One Monte Carlo iteration: inputs -> simulation -> observed delays -> matrix.
// All state is local and the network is read-only, so calls may run concurrently
// as long as their simulator seeds (hence output files) differ.
ScenarioResult run_scenario(const bg::BelgradeNetwork& network, const Experiment& experiment,
                            const Scenario& scenario, const RunOptions& options);

// Runs all scenarios; results[i] belongs to scenarios[i] for any thread count.
// In export modes old seed_*.csv matrices in the folder are removed first, because the optimizer
// reads every CSV it finds there.
std::vector<ScenarioResult> run_monte_carlo(const bg::BelgradeNetwork& network, const Experiment& experiment,
                                            const std::vector<Scenario>& scenarios, const RunOptions& options,
                                            int threads);

std::vector<TravelTimeMatrix> matrices_of(const std::vector<ScenarioResult>& results);

// Exact comparison (no tolerance) of everything except the running time.
bool same_results(const std::vector<ScenarioResult>& a, const std::vector<ScenarioResult>& b);

// One row per scenario: ID, seed, inputs, uniform numbers, status and timing.
void write_scenarios(const std::vector<ScenarioResult>& results, const ScenarioModel& model,
                     const std::filesystem::path& path);
// One row per directed leg.
void write_leg_statistics(const std::vector<ScenarioResult>& results, const std::filesystem::path& path);

} // namespace hpc
