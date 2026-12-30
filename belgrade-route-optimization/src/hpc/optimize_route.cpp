// optimize_route: compares visiting orders on Monte Carlo travel-time matrices.
//
//   optimize_route configs/hpc/optimization_synthetic.yaml [--root DIR]
//   optimize_route configs/hpc/optimization_central.yaml   [--root DIR]
//
// With a `synthetic` section the matrices are generated from the seed, so no map
// is needed. Otherwise every *.csv in the `matrices` folder is one scenario and
// the itinerary is read from the simulator config named in `scenario`.
#include "optimizer.hpp"
#include "yaml.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

namespace {

namespace fs = std::filesystem;

struct Instance {
    int id = 0;
    hpc::ScenarioSet scenarios;
    hpc::ItineraryProblem problem;
};

double uniform(std::mt19937_64& rng) {
    // Same numbers on every C++ standard library (see variance_reduction.cpp).
    return static_cast<double>(rng() >> 11) * 0x1.0p-53;
}

// Random places in a 3 km square. Walking there and back differs by up to 20%.
// Every scenario has one city-wide delay factor (correlates all legs) and every
// leg has its own mean delay and its own noise.
Instance synthetic_instance(int id, int stops, int scenario_count, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    const auto n = static_cast<std::size_t>(stops) + 2;
    Instance instance;
    instance.id = id;
    std::vector<double> x(n), y(n);
    for (std::size_t i = 0; i < n; ++i) {
        x[i] = 3000 * uniform(rng);
        y[i] = 3000 * uniform(rng);
        instance.scenarios.places.push_back("P" + std::to_string(i));
    }
    hpc::TravelTimeMatrix base(n, std::vector<double>(n, 0)), exposure = base;
    for (std::size_t a = 0; a < n; ++a)
        for (std::size_t b = 0; b < n; ++b) {
            if (a == b) continue;
            base[a][b] = std::hypot(x[a] - x[b], y[a] - y[b]) / 1.35 * (1 + 0.2 * uniform(rng));
            exposure[a][b] = 0.6 * uniform(rng);
        }
    for (int s = 0; s < scenario_count; ++s) {
        const double city = -std::log(1 - uniform(rng)); // exponential, mean 1
        auto matrix = base;
        for (std::size_t a = 0; a < n; ++a)
            for (std::size_t b = 0; b < n; ++b)
                matrix[a][b] *= 1 + exposure[a][b] * city * (0.5 + uniform(rng));
        instance.scenarios.times.push_back(std::move(matrix));
    }
    instance.problem.start = 0;
    instance.problem.end = n - 1;
    for (std::size_t i = 1; i + 1 < n; ++i) instance.problem.stops.push_back(i);
    return instance;
}

Instance load_instance(const cm::YamlNode& config, const fs::path& root) {
    const auto scenario_path = config["scenario"].str("");
    if (scenario_path.empty()) throw std::invalid_argument("scenario is missing in the config");
    const auto scenario = cm::YamlNode::load_file((root / scenario_path).string());
    const fs::path folder = root / config["matrices"].str("");
    std::vector<std::string> paths;
    if (fs::is_directory(folder))
        for (const auto& entry : fs::directory_iterator(folder))
            if (entry.path().extension() == ".csv") paths.push_back(entry.path().string());
    if (paths.empty())
        throw std::runtime_error("no scenario matrices in " + folder.string()
                                 + " (run tools/optimization_campaign.py first)");
    std::sort(paths.begin(), paths.end());

    const auto& itinerary = scenario["tourist_itinerary"];
    Instance instance;
    instance.scenarios = hpc::load_scenarios(paths, config["time_column"].str("estimated_s"));
    instance.problem = hpc::make_problem(instance.scenarios, itinerary["start"].str(""),
                                         itinerary["attractions"].strs(), itinerary["end"].str(""));
    return instance;
}

void solve(const Instance& instance, const std::vector<double>& lambdas,
           const hpc::OptimizerOptions& options, std::ostream& out, bool print) {
    for (const double lambda : lambdas) {
        const auto results = hpc::optimize_route(instance.problem, instance.scenarios.times,
                                                 lambda, options);
        double optimum = hpc::kInfeasible;
        for (const auto& result : results)
            if (result.method == "exact") optimum = result.score.objective;
        for (const auto& result : results) {
            std::string route;
            for (const auto place : result.route)
                route += (route.empty() ? "" : " > ") + instance.scenarios.places[place];
            const auto& score = result.score;
            out << instance.id << ',' << instance.problem.stops.size() << ','
                << instance.scenarios.times.size() << ',' << lambda << ',' << result.method << ','
                << score.feasible() << ',';
            // An infeasible route has empty values, so it cannot be mistaken for a cheap one.
            if (score.feasible())
                out << score.objective << ',' << score.mean << ',' << score.standard_deviation;
            else out << ",,";
            out << ',';
            if (score.feasible() && optimum < hpc::kInfeasible && optimum > 0)
                out << 100 * (score.objective - optimum) / optimum;
            out << ',' << result.evaluations << ',' << 1000 * result.seconds << ',' << route << ','
                << (options.criterion == hpc::RiskCriterion::SD ? "sd" : "cvar95") << '\n';
            if (print)
                std::printf("lambda %.2f  %-16s J=%9.1f s  E=%9.1f s  SD=%7.1f s  %9.4f ms  %s\n",
                            lambda, result.method.c_str(), score.objective, score.mean,
                            score.standard_deviation, 1000 * result.seconds, route.c_str());
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2 && !(argc == 4 && std::string(argv[2]) == "--root"))
            throw std::invalid_argument("usage: optimize_route <config.yaml> [--root DIR]");
        const fs::path root = argc == 4 ? argv[3] : ".";
        const auto config = cm::YamlNode::load_file(argv[1]);
        auto lambdas = config["lambdas"].nums();
        if (lambdas.empty()) lambdas = {0, 0.5, 1, 2};
        const int exact_max_stops = config["exact_max_stops"].integer(9);
        if (exact_max_stops < 0) throw std::invalid_argument("exact_max_stops must be nonnegative");
        hpc::OptimizerOptions options;
        options.criterion = hpc::parse_criterion(config["monte_carlo"]["criterion"].str("sd"));
        options.exact_max_stops = static_cast<std::size_t>(exact_max_stops);
        options.timing_repetitions = config["timing_repetitions"].integer(5);

        const fs::path folder =
            root / config["output"].str("results/outputs/" + config["name"].str("optimization"));
        fs::create_directories(folder);
        const auto path = folder / "optimization.csv";
        std::ofstream out(path);
        if (!out) throw std::runtime_error("cannot write " + path.string());
        out.precision(10);
        out << "instance,stops,scenarios,lambda,method,feasible,objective_s,mean_s,sd_s,"
               "gap_percent,evaluations,runtime_ms,route,criterion\n";

        const auto& synthetic = config["synthetic"];
        if (synthetic.kind() == cm::YamlNode::Map) {
            const int seed = config["seed"].integer(20261223);
            const int instances = synthetic["instances"].integer(20);
            const int scenarios = synthetic["scenarios"].integer(100);
            if (seed < 0 || instances < 1 || scenarios < 2)
                throw std::invalid_argument("use a nonnegative seed, an instance and two scenarios");
            int id = 0;
            for (const double stops : synthetic["stops"].nums()) {
                if (stops < 1) throw std::invalid_argument("every instance needs a stop");
                for (int i = 0; i < instances; ++i, ++id)
                    solve(synthetic_instance(id, static_cast<int>(stops), scenarios,
                                             static_cast<std::uint64_t>(seed) + static_cast<std::uint64_t>(id)),
                          lambdas, options, out, false);
                std::printf("%2.0f stops: %d instances done\n", stops, instances);
            }
        } else {
            const auto instance = load_instance(config, root);
            solve(instance, lambdas, options, out, true);
            const auto& times = instance.scenarios.times;
            if (times.size() > 1 && std::equal(times.begin() + 1, times.end(), times.begin()))
                std::printf("WARNING: all scenarios have identical times, so SD is 0. The matrices "
                            "need preference congestion_aware_time.\n");
        }
        std::printf("output: %s\n", path.string().c_str());
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
