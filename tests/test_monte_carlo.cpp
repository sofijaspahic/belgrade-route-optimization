#include "monte_carlo.hpp"
#include "parallel_runner.hpp"
#include "statistics.hpp"
#include "yaml.hpp"

#include <atomic>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

#include <omp.h>

namespace {

namespace fs = std::filesystem;
constexpr double kInfinity = std::numeric_limits<double>::infinity();

void check(bool condition, const std::string& label) {
    if (!condition) throw std::runtime_error(label);
}
void near(double actual, double expected, double tolerance, const std::string& label) {
    if (!(std::abs(actual - expected) <= tolerance))
        throw std::runtime_error(label + ": expected " + std::to_string(expected) + ", got " + std::to_string(actual));
}
template <class F>
void rejects(F&& action, const std::string& label) {
    try {
        action();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(label + " must be rejected");
}

void test_statistics() {
    // Reference values: numpy (ddof=1, default percentile) and scipy.stats.t.
    const auto s = hpc::summarize_sample({4, 1, kInfinity, 3, 2, 10});
    check(s.count == 5 && s.missing == 1, "missing routes are counted, not averaged");
    near(s.mean, 4, 1e-12, "mean");
    near(s.variance, 12.5, 1e-12, "sample variance divides by n - 1");
    near(s.median, 3, 1e-12, "median");
    near(s.p25, 2, 1e-12, "p25");
    near(s.p95, 8.8, 1e-12, "p95");
    near(s.ci95_high - s.mean, 2.7764451051977987 * std::sqrt(12.5 / 5), 1e-9, "t interval");
    near(hpc::student_t95(1), 12.706204736432095, 1e-8, "t, 1 degree");
    near(hpc::student_t95(2), 4.302652729911275, 1e-8, "t, 2 degrees");
    near(hpc::student_t95(3), 3.182446305284263, 1e-8, "t, 3 degrees");
    near(hpc::student_t95(29), 2.045229642132703, 1e-8, "t, 29 degrees");
    near(hpc::student_t95(279), 1.968503, 1e-5, "t, 279 degrees");
    const auto none = hpc::summarize_sample({kInfinity, kInfinity});
    check(none.count == 0 && none.missing == 2 && std::isnan(none.mean), "no route at all has no mean");
    check(std::isnan(hpc::summarize_sample({5}).variance), "one value has no variance");
    rejects([] { hpc::summarize_sample({1, -1}); }, "a negative time");
    const auto points = hpc::convergence({4, 1, 3, 2, 10});
    check(points.size() == 4 && points.back().count == 5, "convergence points");
    near(points.back().mean, s.mean, 1e-12, "last convergence point");
    near(points.back().ci95_low, s.ci95_low, 1e-12, "last convergence interval");
}

void test_generator() {
    near(hpc::inverse_normal(0.975), 1.959963984540054, 1e-9, "normal quantile");
    const hpc::FactorDistribution factor{0.2, 0.5, 2.0};
    near(hpc::sample_factor(0, factor), 0.5, 1e-9, "lower bound");
    near(hpc::sample_factor(1, factor), 2.0, 1e-9, "upper bound");
    double previous = 0, sum = 0;
    constexpr int grid = 4000;
    for (int i = 0; i < grid; ++i) {
        const double value = hpc::sample_factor((i + 0.5) / grid, factor);
        check(value > previous, "a factor grows with u");
        previous = value;
        sum += value;
    }
    near(sum / grid, 1, 2e-3, "mean of a factor");
    near(hpc::sample_factor(0.3, {0, 0.5, 2}), 1, 0, "cv = 0 is deterministic");

    bg::BelgradeConfig base;
    base.steps = 14400; // one hour
    base.dt = 0.25;
    base.cars = 60;
    base.bicycles = 0;
    base.pedestrians = 600;
    base.tourists = 6;
    base.arrival_rates_per_minute = {{2, 0, 0, 3}}; // pedestrians: default 600 / 60 min
    const hpc::ScenarioModel model;
    std::vector<double> u(hpc::kDimensions, 0.5);
    const auto level = [&](double value) {
        u[hpc::kDemandLevel] = value;
        return hpc::make_inputs(u, base, model).level;
    };
    check(level(0) == 0 && level(0.2499) == 0 && level(0.25) == 1 && level(0.75) == 2 && level(1) == 2,
          "demand level boundaries");
    u[hpc::kDemandLevel] = 0.5;
    const auto middle = hpc::make_inputs(u, base, model);
    u[hpc::kDemandLevel] = 1;
    const auto high = hpc::make_inputs(u, base, model);
    near(high.pedestrians_per_minute / middle.pedestrians_per_minute, 1.6, 1e-12, "level scales demand");
    near(high.tourist_speed_mps, middle.tourist_speed_mps, 0, "level does not change speeds");
    check(middle.bicycles_per_minute == 0, "a mode without agents stays empty");
    near(middle.pedestrians_per_minute, 10, 0.3, "default rate");

    const auto config = hpc::make_config(base, high, 7);
    check(config.seed == 7 && config.demand_multiplier == 1, "demand is applied once");
    near(config.arrival_rates_per_minute[3], 3, 0, "tourist probes do not depend on demand");
    check(config.pedestrians > high.pedestrians_per_minute * 60 + 5 * std::sqrt(high.pedestrians_per_minute * 60),
          "the agent count does not cut the Poisson process");
    check(config.csv_path.empty() && config.congestion_snapshots_path.empty(), "no shared output files");

    u.pop_back();
    rejects([&] { hpc::make_inputs(u, base, model); }, "a short uniform vector");
    u.push_back(1.5);
    rejects([&] { hpc::make_inputs(u, base, model); }, "a number outside [0, 1]");
    rejects([] {
        hpc::ScenarioModel broken;
        broken.levels[0].probability = 0.5;
        hpc::require_valid_model(broken);
    }, "probabilities that do not add up to 1");

    const auto few = hpc::plain_scenarios(3, 12345, 1001), many = hpc::plain_scenarios(50, 12345, 1001);
    check(few[2].uniforms == many[2].uniforms && few[2].simulator_seed == 1003, "a longer run extends a shorter one");
    check(few[0].uniforms != few[1].uniforms, "scenarios differ");
    check(hpc::plain_scenarios(3, 54321, 2001)[0].uniforms != few[0].uniforms, "evaluation inputs are new");
}

// Arrivals in the real simulator: the mean and the variance of the count must
// both be close to rate * time, as for a Poisson process.
void test_arrivals_are_poisson(const bg::BelgradeNetwork& network, const hpc::Experiment& experiment) {
    auto base = experiment.base;
    base.cars = base.bicycles = base.tourists = 0;
    base.pedestrians = 40;
    base.arrival_rates_per_minute = {{0, 0, 6, 0}};
    base.steps = 1200; // 5 minutes, so 30 expected arrivals
    hpc::ScenarioInputs inputs;
    inputs.pedestrians_per_minute = 6;
    inputs.car_speed_mps = 13;
    inputs.bicycle_speed_mps = 5;
    inputs.pedestrian_speed_mps = inputs.tourist_speed_mps = 1.35;
    double sum = 0, squares = 0;
    constexpr int runs = 200;
    for (int seed = 0; seed < runs; ++seed) {
        const auto result = bg::run_belgrade(network, hpc::make_config(base, inputs, static_cast<std::uint64_t>(seed)));
        const double count = result.metrics.pedestrians.generated;
        sum += count;
        squares += count * count;
    }
    const double mean = sum / runs, variance = (squares - runs * mean * mean) / (runs - 1);
    near(mean, 30, 1.6, "mean number of arrivals");          // 4 standard errors
    near(variance / mean, 1, 0.4, "index of dispersion");    // 4 standard errors
}

void test_runner() {
    const int previous = omp_get_max_threads();
    const int dynamic = omp_get_dynamic();
#if _OPENMP >= 200805
    const int levels = omp_get_max_active_levels();
#endif
    for (const int threads : {1, 2, 4}) {
        std::vector<int> visits(100, 0);
        std::atomic<int> inner{1};
        hpc::run_tasks(100, threads, [&](int i) {
            ++visits[static_cast<std::size_t>(i)];
#pragma omp parallel
            if (omp_get_num_threads() > inner) inner = omp_get_num_threads();
        });
        for (const int count : visits) check(count == 1, "every task runs exactly once");
        check(inner == 1, "no nested parallelism");
        try {
            hpc::run_tasks(20, threads, [](int i) {
                if (i == 7 || i == 13) throw std::runtime_error(std::to_string(i));
            });
            throw std::logic_error("a failure must be reported");
        } catch (const std::runtime_error& error) {
            check(std::string(error.what()) == "7", "the first failed task is reported");
        }
    }
    check(omp_get_dynamic() == dynamic && omp_get_max_threads() == previous, "restore team settings");
#if _OPENMP >= 200805
    check(omp_get_max_active_levels() == levels, "restore nesting");
#endif
    omp_set_num_threads(3);
    hpc::run_sequential(1, [](int) {});
    check(omp_get_max_threads() == 3, "OpenMP settings are restored");
}

void test_monte_carlo(const bg::BelgradeNetwork& network, const hpc::Experiment& experiment, const fs::path& folder) {
    const auto scenarios = hpc::plain_scenarios(12, 12345, 1001);
    hpc::RunOptions options{folder / "sequential", true};
    fs::create_directories(options.folder / "matrices");
    std::ofstream(options.folder / "matrices" / "seed_9999.csv") << "stale";
    const auto sequential = hpc::run_monte_carlo(network, experiment, scenarios, options, 1);
    check(!fs::exists(options.folder / "matrices" / "seed_9999.csv"), "old matrices are removed");
    for (const int threads : {2, 4}) {
        const auto parallel = hpc::run_monte_carlo(network, experiment, scenarios, {folder / "parallel", false}, threads);
        check(hpc::same_results(sequential, parallel), "same matrices on " + std::to_string(threads) + " threads");
    }

    // A single scenario does not depend on which other scenarios were run.
    const auto alone = hpc::run_scenario(network, experiment, scenarios[5], {folder / "alone", false});
    check(alone.seconds == sequential[5].seconds, "scenarios are independent");

    bool varies = false;
    for (const auto& result : sequential) {
        check(result.places.size() == 3 && result.missing == 0, "all attractions are present");
        check(result.seconds[0][0] == 0 && result.seconds[0][1] > 0, "seconds between attractions");
        varies |= result.seconds != sequential.front().seconds;
        // The delays collected in memory are those of congestion_snapshots.csv.
        const auto csv = options.folder / "snapshots" / ("seed_" + std::to_string(result.seed)) / "congestion_snapshots.csv";
        const auto from_file = bg::load_congestion_delays(csv.string(), bg::Mode::Pedestrian);
        const auto config = hpc::make_config(experiment.base, result.inputs, result.seed);
        const auto in_memory = bg::run_belgrade(network, config).observed_delays[2];
        check(!in_memory.empty() && from_file.size() == in_memory.size(), "same observed edges");
        for (const auto& [edge, delay] : in_memory) {
            check(from_file.at(edge).samples == delay.samples, "same number of traversals");
            near(from_file.at(edge).mean_delay_seconds, delay.mean_delay_seconds, 1e-3, "same delay");
        }
    }
    check(varies, "scenarios give different costs");

    // The per-step counters also drive maximum queues and optional detailed snapshots.
    auto cfg = hpc::make_config(experiment.base,sequential.front().inputs,sequential.front().seed);
    cfg.reuse_step_storage = false;
    cfg.congestion_snapshots_path = (folder/"base.csv").string();
    const auto before = bg::run_belgrade(network,cfg);
    cfg.reuse_step_storage = true;
    cfg.congestion_snapshots_path = (folder/"reuse.csv").string();
    const auto after = bg::run_belgrade(network,cfg);
    check(!before.edge_observations.empty() && before.edge_observations.size()==after.edge_observations.size(),
          "same observed edges after storage reuse");
    for (std::size_t i=0;i<before.edge_observations.size();++i) {
        const auto& a = before.edge_observations[i];
        const auto& b = after.edge_observations[i];
        check(a.edge_id==b.edge_id && a.maximum_occupancy==b.maximum_occupancy && a.maximum_queue==b.maximum_queue,
              "same occupancy and queues");
    }
    std::ifstream old_snapshots(folder/"base.csv"), new_snapshots(folder/"reuse.csv");
    check(old_snapshots && new_snapshots && std::equal(std::istreambuf_iterator<char>(old_snapshots), {},
          std::istreambuf_iterator<char>(new_snapshots), {}), "unchanged congestion snapshots");

    // Close every edge: routes are missing, not free.
    auto closed = experiment;
    closed.base.tourists = closed.base.cars = closed.base.bicycles = closed.base.pedestrians = 0;
    for (int edge = 0; edge < network.edge_count(); ++edge) closed.base.closed_edges.insert(edge);
    const auto blocked = hpc::run_scenario(network, closed, scenarios[0], {folder / "closed", false});
    check(blocked.missing == 6 && blocked.seconds[0][1] == kInfinity, "a missing route is +infinity");
    for (auto io : {hpc::MatrixIO::Export, hpc::MatrixIO::Memory}) {
        closed.io = io;
        closed.base.reuse_step_storage = true;
        auto direct = hpc::run_scenario(network,closed,scenarios[0],{folder/"blocked_direct",false});
        check(direct.places == blocked.places && direct.seconds == blocked.seconds && direct.missing == 6,
              "missing directed legs and diagonal agree in every matrix mode");
    }

    hpc::write_scenarios(sequential, experiment.model, folder / "scenarios.csv");
    hpc::write_leg_statistics({blocked, sequential[0], sequential[1]}, folder / "leg_statistics.csv");
    std::ifstream legs(folder / "leg_statistics.csv");
    std::string line;
    std::getline(legs, line);
    std::getline(legs, line);
    check(line.find(",2,1,") != std::string::npos, "a leg reports 2 available and 1 missing");
    auto repeated = scenarios;
    repeated[1].simulator_seed = repeated[0].simulator_seed;
    rejects([&] { hpc::run_monte_carlo(network, experiment, repeated, options, 2); }, "a repeated simulator seed");
}

void test_configuration(const fs::path& root) {
    const std::string start = "simulation:\n  duration_seconds: 600\nmonte_carlo:\n  distributions:\n";
    const auto good = hpc::load_experiment(cm::YamlNode::parse(
        start + "    demand_levels:\n      calm: {probability: 0.4, multiplier: 0.5}\n"
                "      busy: {probability: 0.6, multiplier: 2}\n    walking_speed: {cv: 0.1}\n"), root);
    check(good.model.levels.size() == 2 && good.model.levels[1].name == "busy", "levels from YAML");
    near(good.model.walking_speed.cv, 0.1, 0, "factor from YAML");
    near(good.model.walking_speed.maximum, 1.15, 0, "unspecified field keeps its default");
    rejects([&] { hpc::load_experiment(cm::YamlNode::parse(start + "    walkin_speed: {cv: 0.1}\n"), root); },
            "a misspelled distribution");
}

} // namespace

int main(int argc, char** argv) {
    try {
        const fs::path root = argc > 1 ? argv[1] : ".";
        const fs::path folder = fs::temp_directory_path() / "crowdless_test_monte_carlo";
        fs::remove_all(folder);
        test_statistics();
        test_generator();
        test_runner();
        test_configuration(root);

        const auto experiment =
            hpc::load_experiment(cm::YamlNode::load_file((root / "tests/data/monte_carlo_test.yaml").string()), root);
        bg::BelgradeNetwork network;
        network.load(experiment.base.data_dir, experiment.base.network_options);
        omp_set_num_threads(1); // for the direct simulator calls below
        test_arrivals_are_poisson(network, experiment);
        test_monte_carlo(network, experiment, folder);
        fs::remove_all(folder);
        std::cout << "Monte Carlo tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
}
