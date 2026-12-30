// run_monte_carlo: scenarios -> simulations -> matrices -> statistics -> route check.
//
//   run_monte_carlo configs/hpc/monte_carlo_ture.yaml [--root DIR] [--threads 1,2,4]
//
// 1. Runs the training scenarios for every thread count (benchmark) and checks
//    that all runs give exactly the same matrices.
// 2. Writes the statistics of every leg and the convergence of the initial route.
// 3. Picks a visiting order with the existing optimizer.
// 4. Compares the initial and the selected order in the full simulator on new
//    scenarios that were not used in steps 1-3.
#include "monte_carlo.hpp"
#include "optimizer.hpp"
#include "parallel_runner.hpp"
#include "statistics.hpp"
#include "yaml.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;
using Results = std::vector<hpc::ScenarioResult>;

double seconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

std::ofstream open_file(const fs::path& path) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path.string());
    out.precision(12);
    return out;
}

std::vector<int> parse_threads(const std::string& text) {
    std::vector<int> values;
    std::stringstream input(text);
    for (std::string cell; std::getline(input, cell, ',');) values.push_back(std::stoi(cell));
    return values;
}

std::string join(const std::vector<std::string>& names) {
    std::string text;
    for (const auto& name : names) text += (text.empty() ? "" : " > ") + name;
    return text;
}

// Repeats the same scenarios for every thread count and returns their results.
Results benchmark(const bg::BelgradeNetwork& network, const hpc::Experiment& experiment,
                  const std::vector<hpc::Scenario>& scenarios, const hpc::RunOptions& options,
                  const std::vector<int>& threads, int repetitions, const fs::path& path) {
    auto out = open_file(path);
    out << "threads,scenarios,repetitions,median_s,min_s,max_s,speedup,efficiency,logical_processors,identical\n";
    auto runs = open_file(path.parent_path() / "benchmark_runs.csv");
    runs << "threads,repetition,scenarios,seconds,matched_reference\n";
    // Warm-up: first touch of the map pages and of the file system cache.
    hpc::run_tasks(1, 1, [&](int) { hpc::run_scenario(network, experiment, scenarios.front(), options); });

    Results reference;
    double sequential = 0;
    for (const int count : threads) {
        std::vector<double> times;
        for (int repetition = 0; repetition < repetitions; ++repetition) {
            const auto start = std::chrono::steady_clock::now();
            auto results = hpc::run_monte_carlo(network, experiment, scenarios, options, count);
            times.push_back(seconds_since(start));
            if (reference.empty()) reference = std::move(results);
            else if (!hpc::same_results(reference, results))
                throw std::runtime_error("results on " + std::to_string(count) + " threads differ from the first run");
            runs << count << ',' << repetition + 1 << ',' << scenarios.size() << ',' << times.back()
                 << ',' << (count != threads.front() || repetition != 0) << std::endl;
        }
        std::sort(times.begin(), times.end());
        const double median = hpc::percentile(times, 0.5);
        if (count == 1) sequential = median;
        out << count << ',' << scenarios.size() << ',' << repetitions << ',' << median << ',' << times.front() << ','
            << times.back() << ',';
        // Speedup is defined only against the sequential runner.
        if (sequential > 0) out << sequential / median << ',' << sequential / median / count;
        else out << ',';
        out << ',' << hpc::hardware_threads() << ",1\n";
        out.flush();
        std::printf("  %2d threads: median %8.2f s", count, median);
        if (sequential > 0)
            std::printf("  speedup %5.2f  efficiency %4.0f%%", sequential / median, 100 * sequential / median / count);
        std::printf("%s\n", count > hpc::hardware_threads() ? "  (more threads than processors)" : "");
        std::fflush(stdout);
    }
    return reference;
}

std::vector<double> route_totals(const hpc::Route& route, const Results& results) {
    std::vector<double> totals;
    for (const auto& result : results) {
        double total = 0;
        for (std::size_t i = 1; i < route.size(); ++i) total += result.seconds[route[i - 1]][route[i]];
        totals.push_back(total);
    }
    return totals;
}

void print_summary(const char* label, const hpc::SampleSummary& s) {
    std::printf("%s: mean %.1f s, 95%% CI [%.1f, %.1f], SD %.1f, median %.1f, p95 %.1f, n=%zu, missing=%zu\n", label,
                s.mean, s.ci95_low, s.ci95_high, s.standard_deviation, s.median, s.p95, s.count, s.missing);
}

int run(const std::string& config_path, const fs::path& root, std::vector<int> threads) {
    const auto config = cm::YamlNode::load_file(config_path);
    const auto experiment = hpc::load_experiment(config, root);
    const auto& settings = config["monte_carlo"];
    const int count = settings["scenarios"].integer(100);
    const int evaluation_count = settings["evaluation_scenarios"].integer(0);
    const int repetitions = settings["repetitions"].integer(1);
    const int seed = config["simulation"]["seed"].integer(1001);
    const int evaluation_seed = settings["evaluation_seed"].integer(2001);
    const int input_seed = settings["input_seed"].integer(12345);
    const int evaluation_input_seed = settings["evaluation_input_seed"].integer(54321);
    const double lambda = settings["lambda"].num(1), deadline = settings["deadline_s"].num(0);
    const auto criterion = settings["criterion"].str("sd");
    hpc::OptimizerOptions optimizer;
    optimizer.criterion = hpc::parse_criterion(criterion);
    optimizer.timing_repetitions = 1; // use optimize_route for solver timings
    if (!std::isfinite(lambda) || lambda < 0 || !std::isfinite(deadline) || deadline < 0)
        throw std::invalid_argument("lambda and deadline_s must be finite and nonnegative");
    if (threads.empty())
        for (const double value : settings["threads"].nums()) threads.push_back(static_cast<int>(value));
    if (threads.empty()) threads.push_back(hpc::hardware_threads());
    std::sort(threads.begin(), threads.end()); // the sequential run is the reference for speedup
    if (count < 2 || evaluation_count < 0 || evaluation_count == 1 || repetitions < 1 || threads.front() < 1)
        throw std::invalid_argument("use at least two scenarios, one repetition and positive thread counts");
    if (seed < 0 || evaluation_seed < 0 || input_seed < 0 || evaluation_input_seed < 0)
        throw std::invalid_argument("seeds must be nonnegative");
    if (evaluation_count && (input_seed == evaluation_input_seed ||
                             (seed < 0LL + evaluation_seed + evaluation_count && evaluation_seed < 0LL + seed + count)))
        throw std::invalid_argument("training and evaluation scenarios must use different seeds");

    const fs::path folder = root / config["output"].str("results/outputs/" + experiment.name);
    fs::create_directories(folder);
    const auto load_start = std::chrono::steady_clock::now();
    bg::BelgradeNetwork network;
    network.load(experiment.base.data_dir, experiment.base.network_options);
    std::printf("%s: %d scenarios, map loaded once in %.2f s, %d logical processors\n", experiment.name.c_str(), count,
                seconds_since(load_start), hpc::hardware_threads());

    // 1-2. Training scenarios.
    hpc::RunOptions options{folder / "train", settings["save_snapshots"].boolean(false)};
    const auto training = benchmark(network, experiment, hpc::plain_scenarios(count, input_seed, seed), options,
                                    threads, repetitions, folder / "benchmark.csv");
    hpc::write_scenarios(training, experiment.model, options.folder / "scenarios.csv");
    hpc::write_leg_statistics(training, options.folder / "leg_statistics.csv");

    const auto& tour = experiment.base.tourist_itinerary;
    const hpc::ScenarioSet set{training.front().places, hpc::matrices_of(training)};
    const auto& matrices = set.times;
    const auto problem = hpc::make_problem(set, tour.start_name, tour.attraction_names, tour.end_name);
    hpc::Route initial{problem.start};
    initial.insert(initial.end(), problem.stops.begin(), problem.stops.end());
    initial.push_back(problem.end);
    const auto names = [&](const hpc::Route& route) {
        std::vector<std::string> result;
        for (const auto place : route) result.push_back(set.places[place]);
        return result;
    };

    const auto totals = route_totals(initial, training);
    auto convergence_file = open_file(options.folder / "convergence.csv");
    convergence_file << "n,total_s,mean_s,sd_s,ci95_low_s,ci95_high_s\n";
    std::vector<double> available;
    for (const double total : totals)
        if (std::isfinite(total)) available.push_back(total);
    for (const auto& point : hpc::convergence(available))
        convergence_file << point.count << ',' << available[point.count - 1] << ',' << point.mean << ','
                         << point.standard_deviation << ',' << point.ci95_low << ',' << point.ci95_high << '\n';
    convergence_file.close();
    std::printf("\nInitial order: %s\n", join(names(initial)).c_str());
    print_summary("  training matrices", hpc::summarize_sample(totals));

    // 3. The existing optimizer and risk module read the same matrices.
    const auto candidates = hpc::optimize_route(problem, matrices, lambda, optimizer);
    const hpc::OptimizationResult* best = nullptr;
    for (const auto& result : candidates) {
        if (!result.score.feasible()) continue;
        if (!best || result.score.objective < best->score.objective || result.method == "exact")
            best = &result;
    }
    if (!best) throw std::runtime_error("no feasible visiting order found on training scenarios");
    const auto& selected = best->route;
    std::printf("Criterion: %s, lambda %.3f, method %s, J %.3f s\n",
                criterion.c_str(), lambda, best->method.c_str(), best->score.objective);
    std::printf("Selected order: %s\n", join(names(selected)).c_str());
    const auto selected_totals = hpc::summarize_sample(route_totals(selected, training));
    print_summary("  training matrices", selected_totals);
    {
        auto out = open_file(options.folder / "route_totals.csv");
        out << "order,route,seed,total_s\n";
        for (const auto& [label, route] : {std::pair<const char*, const hpc::Route&>{"initial", initial},
                                           {"selected", selected}}) {
            const auto values = route_totals(route, training);
            for (std::size_t i = 0; i < values.size(); ++i) {
                out << label << ',' << join(names(route)) << ',' << training[i].seed << ',';
                if (std::isfinite(values[i])) out << values[i]; // empty: no route in this scenario
                out << '\n';
            }
        }
    }
    if (selected_totals.missing == 0) {
        const auto assessment = hpc::evaluate_route(selected, matrices, deadline, lambda, {}, optimizer.criterion);
        if (std::abs(assessment.objective - best->score.objective) > 1e-9 * std::max(1.0, assessment.objective))
            throw std::logic_error("optimizer and risk report disagree");
        const auto& risk = assessment.risk;
        auto out = open_file(folder / "risk.csv");
        out << "deadline_s,mean_s,variance_s2,p_late,var95_s,cvar95_s,criterion,lambda,objective_s,method,route\n"
            << deadline << ',' << risk.mean << ',' << risk.variance << ',' << risk.deadline_probability
            << ',' << risk.var95 << ',' << risk.cvar95 << ',' << criterion << ',' << lambda << ','
            << assessment.objective << ',' << best->method << ',' << join(names(selected)) << '\n';
        std::printf("  risk: P(T > %.0f s) = %.3f, VaR95 = %.1f s, CVaR95 = %.1f s\n", deadline,
                    risk.deadline_probability, risk.var95, risk.cvar95);
    }

    // 4. Full simulator on new scenarios. Both orders see the same inputs and
    // seeds. Interactions with tourists may still change the observed traffic.
    if (evaluation_count == 0) return 0;
    const auto scenarios = hpc::plain_scenarios(evaluation_count, evaluation_input_seed, evaluation_seed);
    const auto evaluate = [&](const hpc::Route& route, const char* label) {
        auto variant = experiment;
        const auto order = names(route);
        variant.base.tourist_itinerary.attraction_names.assign(order.begin() + 1, order.end() - 1);
        const hpc::RunOptions target{folder / "evaluation" / label, false};
        auto results = hpc::run_monte_carlo(network, variant, scenarios, target, threads.back());
        hpc::write_scenarios(results, experiment.model, target.folder / "scenarios.csv");
        return results;
    };
    const auto before = evaluate(initial, "initial"), after = evaluate(selected, "selected");
    const auto matrix_before = route_totals(initial, before), matrix_after = route_totals(selected, after);
    auto evaluation = open_file(folder / "evaluation.csv");
    evaluation << "seed,initial_simulator_s,selected_simulator_s,initial_matrix_s,selected_matrix_s,"
                  "initial_completed,selected_completed,tourists\n";
    std::vector<double> simulated_before, simulated_after, difference;
    int completed_before = 0, completed_after = 0, tourists = 0;
    for (std::size_t i = 0; i < before.size(); ++i) {
        const auto &x = before[i], &y = after[i];
        // The mean over completed tours is biased when some tourists do not finish.
        const bool complete = x.tourists > 0 && x.completed_tourists == x.tourists && y.completed_tourists == y.tourists;
        evaluation << x.seed << ',';
        if (x.completed_tourists) evaluation << x.tourist_travel_seconds;
        evaluation << ',';
        if (y.completed_tourists) evaluation << y.tourist_travel_seconds;
        evaluation << ',' << matrix_before[i] << ',' << matrix_after[i] << ',' << x.completed_tourists << ','
                   << y.completed_tourists << ',' << x.tourists << '\n';
        completed_before += x.completed_tourists;
        completed_after += y.completed_tourists;
        tourists += x.tourists;
        if (!complete) continue;
        simulated_before.push_back(x.tourist_travel_seconds);
        simulated_after.push_back(y.tourist_travel_seconds);
        difference.push_back(x.tourist_travel_seconds - y.tourist_travel_seconds);
    }
    evaluation.close();
    // Compare the same scenario-level mean travel times for both orders. Never
    // present a conditional tail estimate as the risk of all simulated tours.
    auto test = open_file(folder / "evaluation_risk.csv");
    test << "order,route,criterion,lambda,deadline_s,scenarios,complete_pairs,unfinished_tourists,tourists,"
            "mean_s,p_late,var95_s,cvar95_s,objective_s\n";
    const auto report = [&](const char* label, const hpc::Route& route,
                            const std::vector<double>& values, int completed) {
        test << label << ',' << join(names(route)) << ',' << criterion << ',' << lambda << ',' << deadline
             << ',' << evaluation_count << ',' << values.size() << ',' << tourists - completed << ',' << tourists << ',';
        if (values.size() == scenarios.size()) {
            const auto risk = hpc::summarize_risk(values, deadline);
            test << risk.mean << ',' << risk.deadline_probability << ',' << risk.var95 << ',' << risk.cvar95
                 << ',' << hpc::route_objective(risk, lambda, optimizer.criterion);
        } else test << ",,,,";
        test << '\n';
    };
    report("initial", initial, simulated_before, completed_before);
    report("selected", selected, simulated_after, completed_after);
    std::printf("\nFull simulator, %d new scenarios (completed tours: initial %d/%d, selected %d/%d)\n",
                evaluation_count, completed_before, tourists, completed_after, tourists);
    if (difference.size() < 2) {
        std::printf("  fewer than two scenarios with all tours completed; extend duration_seconds\n");
        return 0;
    }
    print_summary("  initial (complete pairs)", hpc::summarize_sample(simulated_before));
    print_summary("  selected (complete pairs)", hpc::summarize_sample(simulated_after));
    // Not summarize_sample: a saving may be negative.
    const auto saving = hpc::convergence(difference).back();
    std::printf("  paired saving: %.1f s, 95%% CI [%.1f, %.1f], %zu scenarios with all tours completed\n", saving.mean,
                saving.ci95_low, saving.ci95_high, saving.count);
    print_summary("  selected order, matrices of the same scenarios", hpc::summarize_sample(matrix_after));
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::string config;
        fs::path root = ".";
        std::vector<int> threads;
        for (int i = 1; i < argc; ++i) {
            const std::string argument = argv[i];
            if (argument == "--root" && i + 1 < argc) root = argv[++i];
            else if (argument == "--threads" && i + 1 < argc) threads = parse_threads(argv[++i]);
            else if (config.empty() && argument.rfind("--", 0) != 0) config = argument;
            else throw std::invalid_argument("unknown argument " + argument);
        }
        if (config.empty())
            throw std::invalid_argument("usage: run_monte_carlo <config.yaml> [--root DIR] [--threads 1,2,4]");
        return run(config, root, std::move(threads));
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
