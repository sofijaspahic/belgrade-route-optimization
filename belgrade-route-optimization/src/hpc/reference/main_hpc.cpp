#include "attraction_matrix.hpp"
#include "monte_carlo.hpp"
#include "campaign_config.hpp"
#include "parallel_runner.hpp"
#include "statistics.hpp"
#include "travel_forecast.hpp"
#include "yaml.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <omp.h>
#include <stdexcept>


namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using namespace hpc;

std::ofstream csv(const fs::path& path, const char* header) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path.string());
    out.precision(17);
    out << header << '\n';
    return out;
}

struct Campaign {
    ScenarioSet matrices;
    std::vector<ScenarioResult> results;
    double seconds = 0;
};

Campaign execute(const bg::BelgradeNetwork& network, const std::vector<Scenario>& batch,
                 int threads, const fs::path& dir, bool save_snapshots) {
    const int count = static_cast<int>(batch.size());
    if (!fs::create_directory(dir)) throw std::runtime_error("existing campaign folder: " + dir.string());
    Campaign campaign;
    campaign.results.resize(count);
    const auto start = Clock::now();
    run_batch(count, threads, [&](int i) {
        campaign.results[i] = run_iteration(network, batch[i], dir, save_snapshots);
    });
    campaign.seconds = std::chrono::duration<double>(Clock::now() - start).count();
    std::vector<std::string> paths;
    for (const auto& result : campaign.results) paths.push_back(result.matrix_path.string());
    campaign.matrices = load_scenarios(paths);
    return campaign;
}

void write_scenarios(const std::vector<Scenario>& batch, const std::vector<ScenarioResult>& results,
                     const fs::path& dir) {
    auto meta = csv(dir / "scenarios.csv", "id,seed,demand,u0,u1,u2,u3,u4,u5,u6,car_rate,bike_rate,"
                    "ped_rate,car_mps,bike_mps,ped_mps,observed_edges,seconds,matrix");
    for (std::size_t i = 0; i < batch.size(); ++i) {
        const auto& s = batch[i];
        const auto& r = results[i];
        meta << r.id << ',' << r.seed << ',' << s.demand;
        for (double u : s.inputs) meta << ',' << u;
        for (int k = 0; k < 3; ++k) meta << ',' << s.config.arrival_rates_per_minute[k];
        for (int k = 0; k < 3; ++k) meta << ',' << s.config.speeds[k].mean_mps;
        meta << ',' << r.observed_edges << ',' << r.seconds << ',' << r.matrix_path.generic_string() << '\n';
    }
}

// Best speedup this set of scenarios allows with ideal cores: the longest
// thread decides, even when nothing slows the threads down.
double schedule_limit(const std::vector<ScenarioResult>& results, int threads) {
    std::vector<double> busy(static_cast<std::size_t>(threads), 0.0);
    double total = 0;
    for (const auto& result : results) {
        *std::min_element(busy.begin(), busy.end()) += result.seconds;
        total += result.seconds;
    }
    return total / *std::max_element(busy.begin(), busy.end());
}

// Runs the same scenarios for every thread count, `repetitions` times. Odd
// repetitions go through the counts backwards, so that slow drift (temperature,
// clock speed) does not always hit the same thread count.
Campaign measure(const bg::BelgradeNetwork& network, const std::vector<Scenario>& batch,
                 const std::vector<int>& counts, int repetitions, bool save_snapshots, const fs::path& dir) {
    // Not measured: creates the threads and fills the file and memory caches.
    const int warm = counts.back();
    execute(network, {batch.begin(), batch.begin() + warm}, warm, dir / "warmup", false);
    std::error_code ignored;
    fs::remove_all(dir / "warmup", ignored);

    auto runs = csv(dir / "benchmark_runs.csv",
                    "repetition,threads,scenarios,seconds,mean_simulation_s,mean_matrix_s");
    Campaign reference;
    std::vector<std::vector<double>> seconds(counts.size());
    std::vector<double> simulation(counts.size()), matrix(counts.size());
    const double n = static_cast<double>(batch.size());
    for (int r = 0; r < repetitions; ++r)
        for (std::size_t step = 0; step < counts.size(); ++step) {
            const std::size_t k = r % 2 ? counts.size() - 1 - step : step;
            const bool first = r == 0 && k == 0;
            const fs::path folder = dir / (first ? "train" : "check_" + std::to_string(r) + "_" + std::to_string(counts[k]));
            auto current = execute(network, batch, counts[k], folder, first && save_snapshots);
            double sim = 0, mat = 0;
            for (const auto& result : current.results) {
                sim += result.simulation_seconds / n;
                mat += result.matrix_seconds / n;
            }
            seconds[k].push_back(current.seconds);
            simulation[k] += sim / repetitions;
            matrix[k] += mat / repetitions;
            runs << r + 1 << ',' << counts[k] << ',' << batch.size() << ',' << current.seconds << ','
                 << sim << ',' << mat << std::endl;
            std::cout << "Repetition " << r + 1 << '/' << repetitions << ", threads " << counts[k] << ": "
                      << current.seconds << " s" << std::endl;
            if (first) reference = std::move(current);
            else {
                if (current.matrices.places != reference.matrices.places ||
                    current.matrices.times != reference.matrices.times)
                    throw std::runtime_error("matrices differ from the reference run, see " + folder.string());
                std::error_code locked; // a virus scanner may still hold a file
                fs::remove_all(folder, locked);
            }
        }

    const auto median = [](std::vector<double> v) {
        std::sort(v.begin(), v.end());
        const std::size_t mid = v.size() / 2;
        return v.size() % 2 ? v[mid] : 0.5 * (v[mid - 1] + v[mid]);
    };
    auto benchmark = csv(dir / "benchmark.csv",
        "threads,scenarios,repetitions,seconds,min_s,max_s,throughput,speedup,efficiency,schedule_limit,"
        "mean_simulation_s,mean_matrix_s");
    const double baseline = median(seconds.front());
    for (std::size_t k = 0; k < counts.size(); ++k) {
        const double typical = median(seconds[k]);
        const auto [low, high] = std::minmax_element(seconds[k].begin(), seconds[k].end());
        benchmark << counts[k] << ',' << batch.size() << ',' << repetitions << ',' << typical << ','
                  << *low << ',' << *high << ',' << n / typical << ',';
        // Speedup needs a one-thread run of the same scenarios.
        if (counts.front() == 1)
            benchmark << baseline / typical << ',' << baseline / typical / counts[k] << ','
                      << schedule_limit(reference.results, counts[k]);
        else benchmark << ",,";
        benchmark << ',' << simulation[k] << ',' << matrix[k] << '\n';
        if (counts.front() == 1)
            std::cout << counts[k] << " threads: median " << typical << " s, speedup "
                      << baseline / typical << std::endl;
    }
    write_scenarios(batch, reference.results, dir / "train");
    return reference;
}

void summarize(const ScenarioSet& sample, const Route& route, const fs::path& dir,
               double deadline, double lambda) {
    const auto estimate = evaluate_route(route, sample.times, deadline, lambda);
    auto out = csv(dir / "convergence.csv", "n,mean_s,sample_variance,sd_s,median_s,p05_s,p95_s,ci95_low,ci95_high");
    std::vector<double> prefix;
    for (double x : estimate.scenario_totals) {
        prefix.push_back(x);
        if (prefix.size() < 2) continue;
        const auto s = describe(prefix);
        out << prefix.size() << ',' << s.mean << ',' << s.sample_variance << ',' << s.sd << ','
            << s.median << ',' << s.p05 << ',' << s.p95 << ',' << s.ci_low << ',' << s.ci_high << '\n';
    }
    const auto& risk = estimate.risk;
    auto risk_file = csv(dir / "risk.csv", "mean_s,deadline_s,p_late,var95_s,cvar95_s,lambda,objective_s");
    risk_file << risk.mean << ',' << deadline << ',' << risk.deadline_probability << ',' << risk.var95
              << ',' << risk.cvar95 << ',' << lambda << ',' << estimate.objective << '\n';
    std::cout << "Training matrix mean: " << risk.mean << " s, CVaR95: " << risk.cvar95 << " s, P(scenario mean late): "
              << risk.deadline_probability << '\n';
}

// Returns the mean travel time per scenario; NaN when a tour was not finished.
std::vector<double> verify_in_simulator(const bg::BelgradeNetwork& network, const std::vector<Scenario>& batch,
                         const ScenarioSet& train, const Route& route, const fs::path& dir,
                         const std::string& label, int threads, double deadline,
                         const bg::RouteRequest& historical, const TravelForecast& prediction) {
    std::vector<bg::BelgradeResult> results(batch.size());
    run_batch(static_cast<int>(batch.size()), threads, [&](int i) {
        auto cfg = batch[i].config;
        cfg.csv_path.clear();
        cfg.population_metrics_path.clear();
        cfg.edge_metrics_path.clear();
        cfg.tourist_metrics_path.clear();
        cfg.congestion_snapshots_path.clear();
        auto& itinerary = cfg.tourist_itinerary;
        itinerary.attraction_names.clear();
        for (std::size_t j = 1; j + 1 < route.size(); ++j)
            itinerary.attraction_names.push_back(train.places[route[j]]);
        itinerary.preference = historical.preference;
        itinerary.observed_delays = historical.observed_delays;
        results[i] = bg::run_belgrade(network, cfg);
        if (!results[i].safe()) throw std::runtime_error("evaluation safety violation");
    });
    auto out = csv(dir / (label + "_evaluation.csv"),
        "seed,configured,completed,late_completed,mean_travel_s,mean_wait_s,"
        "incomplete,not_generated,estimated_travel_s,error_s,p_late_tourist,observed_late_fraction,"
        "estimated_with_visits_s,mean_with_visits_s,late_with_visits,p_late_with_visits");
    std::vector<double> means;
    auto details = csv(dir / (label + "_tourists.csv"),
        "seed,agent_id,completed,generated,travel_s,visit_s,elapsed_s,late_travel,late_with_visits,reason");
    for (std::size_t i = 0; i < batch.size(); ++i) {
        const auto& m = results[i].metrics;
        const auto seed = batch[i].config.seed;
        int late = 0, late_total = 0;
        double total = 0;
        for (const auto& t : results[i].tourist_records) {
            details << seed << ',' << t.agent_id << ',' << t.completed << ',' << t.generated << ',';
            if (t.completed) {
                const double elapsed = t.completion_seconds - t.departure_seconds;
                late += t.travel_seconds > deadline;
                late_total += elapsed > deadline;
                total += elapsed;
                details << t.travel_seconds << ',' << t.visit_seconds << ',' << elapsed << ','
                        << (t.travel_seconds > deadline) << ',' << (elapsed > deadline);
            } else details << ",,,,";
            details << ',' << t.incomplete_reason << '\n';
        }
        const int completed = m.completed_tourists;
        means.push_back(completed == m.tourists.configured ? m.tourist_travel_seconds / completed
                                                           : std::numeric_limits<double>::quiet_NaN());
        out << seed << ',' << m.tourists.configured << ',' << completed << ',' << late << ',';
        if (completed) out << m.tourist_travel_seconds / completed << ',' << m.tourist_wait_seconds / completed;
        else out << ',';
        out << ',' << m.tourists.generated - completed << ',' << m.tourists.configured - m.tourists.generated
            << ',' << prediction.travel_s << ',';
        if (completed) out << prediction.travel_s - m.tourist_travel_seconds / completed;
        out << ',' << prediction.p_late_travel << ',';
        if (completed) out << static_cast<double>(late) / completed;
        out << ',' << prediction.travel_s + prediction.visit_s << ',';
        if (completed) out << total / completed;
        out << ',' << late_total << ',' << prediction.p_late_with_visits << '\n';
    }
    return means;
}

// Both routes see the same evaluation scenarios, so the pairs are compared.
void compare_routes(const std::vector<Scenario>& batch, const std::vector<double>& baseline,
                    const std::vector<double>& selected, const fs::path& dir) {
    auto pairs = csv(dir / "comparison_scenarios.csv", "seed,demand,baseline_travel_s,selected_travel_s,saving_s");
    std::vector<double> before, savings;
    for (std::size_t i = 0; i < batch.size(); ++i) {
        if (std::isnan(baseline[i]) || std::isnan(selected[i])) continue;
        before.push_back(baseline[i]);
        savings.push_back(baseline[i] - selected[i]);
        pairs << batch[i].config.seed << ',' << batch[i].demand << ',' << baseline[i] << ',' << selected[i]
              << ',' << savings.back() << '\n';
    }
    if (savings.size() < 2) throw std::runtime_error("tours were not finished, extend duration_seconds");
    const auto s = describe(savings);
    const double mean = describe(before).mean;
    auto out = csv(dir / "comparison.csv", "compared_scenarios,scenarios,baseline_mean_s,selected_mean_s,"
                   "saving_s,saving_percent,ci95_low_s,ci95_high_s");
    out << savings.size() << ',' << batch.size() << ',' << mean << ',' << mean - s.mean << ',' << s.mean
        << ',' << 100 * s.mean / mean << ',' << s.ci_low << ',' << s.ci_high << '\n';
    std::cout << "Evaluation: baseline " << mean << " s, selected " << mean - s.mean << " s, saving "
              << s.mean << " s (95% CI " << s.ci_low << " to " << s.ci_high << ")\n";
}

TravelForecast predict(const ScenarioSet& costs, const ScenarioSet& distances, const Route& route,
                       const bg::BelgradeConfig& cfg, double deadline) {
    double length = 0, time = 0;
    for (std::size_t i = 1; i < route.size(); ++i) {
        length += distances.times.front().at(route[i - 1]).at(route[i]);
        time += costs.times.front().at(route[i - 1]).at(route[i]);
    }
    const auto& speed = cfg.speeds[3];
    const double delay = std::max(0.0, time - length / speed.mean_mps);
    return forecast(length, delay, (route.size() - 2) * cfg.tourist_itinerary.default_visit_seconds,
                    deadline, speed);
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::invalid_argument("usage: main_hpc <config.yaml>");
        const auto yaml = cm::YamlNode::load_file(argv[1]);
        const auto base = read_base(yaml);
        const auto& mc = yaml["monte_carlo"];
        const int n = mc["scenarios"].integer(0), m = mc["evaluation_scenarios"].integer(0);
        const int start = yaml.at("simulation.seed").integer(-1), eval = mc["evaluation_seed"].integer(-1);
        const int input = mc["input_seed"].integer(-1), eval_input = mc["evaluation_input_seed"].integer(-1);
        const double lambda = mc["lambda"].num(1), deadline = mc["deadline_s"].num(3000);
        const auto requested = mc["threads"].nums();
        const int repetitions = mc["repetitions"].integer(1);
        const bool save_snapshots = mc["save_snapshots"].boolean(false);
        if (n < 2 || m < 2 || start < 0 || eval < 0 || input < 0 || eval_input < 0 || input == eval_input ||
            !(static_cast<long long>(start) + n <= eval || static_cast<long long>(eval) + m <= start) ||
            requested.empty() || repetitions < 1 || !std::isfinite(lambda) || lambda < 0 ||
            !std::isfinite(deadline) || deadline < 0)
            throw std::invalid_argument("invalid campaign settings or overlapping seeds");
        std::vector<int> counts;
        for (double p : requested) {
            if (!(p >= 1 && p <= n && p == std::floor(p)) || (!counts.empty() && p <= counts.back()))
                throw std::invalid_argument("threads must be increasing whole numbers, at most one per scenario");
            counts.push_back(static_cast<int>(p));
        }
        if (counts.size() > 1 && counts.front() != 1)
            throw std::invalid_argument("a scaling run must start with one thread");
        const int logical = omp_get_num_procs();
        std::cout << "Logical processors: " << logical << std::endl;
        if (counts.back() > logical)
            std::cout << "Warning: " << counts.back() << " threads requested on " << logical
                      << " logical processors; larger counts cannot speed up." << std::endl;
        const auto train = generate_batch(base, n, input, start);
        const auto heldout = generate_batch(base, m, eval_input, eval);
        omp_set_dynamic(0);
        omp_set_max_active_levels(1);
        omp_set_num_threads(1);
        bg::BelgradeNetwork network;
        network.load(base.data_dir, base.network_options);
        const fs::path dir = yaml["output"].str("");
        if (dir.empty() || fs::exists(dir)) throw std::runtime_error("use a new output directory");
        fs::create_directories(dir);
        const Campaign campaign = measure(network, train, counts, repetitions, save_snapshots, dir);
        const ScenarioSet& reference = campaign.matrices;
        const auto& itinerary = base.tourist_itinerary;
        const auto problem = make_problem(reference, itinerary.start_name, itinerary.attraction_names, itinerary.end_name);
        const auto candidates = optimize_route(problem, reference.times, lambda);
        auto best = std::min_element(candidates.begin(), candidates.end(),
            [](const auto& a, const auto& b) { return a.score.objective < b.score.objective; });
        if (!best->score.feasible()) throw std::runtime_error("no feasible route");
        auto routes = csv(dir / "routes.csv", "method,objective_sd_s,mean_s,sd_s,route");
        for (const auto& c : candidates) {
            routes << c.method << ',' << c.score.objective << ',' << c.score.mean << ',' << c.score.standard_deviation << ',';
            for (std::size_t i = 0; i < c.route.size(); ++i)
                routes << (i ? " > " : "") << reference.places[c.route[i]];
            routes << '\n';
        }
        const int threads = std::min({m, counts.back(), logical});
        // The forecast and simulator use the same historical paths. Evaluation
        // seeds are only used for the realized trips, after the forecast is fixed.
        bg::RouteRequest historical;
        historical.preference = bg::RoutePreference::CongestionAwareTime;
        historical.walking_speed_mps = base.speeds[3].mean_mps;
        historical.observed_delays = pool_delays(campaign.results);
        const auto historical_matrix = dir / "historical_matrix.csv";
        bg::write_attraction_matrix(network, historical, base.attractions_path, historical_matrix);
        const std::vector<std::string> files{historical_matrix.string()};
        const auto costs = load_scenarios(files);
        const auto distances = load_scenarios(files, "length_m");
        if (costs.places != reference.places || distances.places != reference.places)
            throw std::runtime_error("different attraction order");
        summarize(reference, best->route, dir, deadline, lambda);
        const auto check = [&](const Route& route, const std::string& label) {
            const auto prediction = predict(costs, distances, route, base, deadline);
            return verify_in_simulator(network, heldout, reference, route, dir, label, threads, deadline,
                                historical, prediction);
        };
        const auto baseline_times = check(candidates.front().route, "baseline");
        auto selected_times = baseline_times;
        if (best->route == candidates.front().route) {
            for (const auto& suffix : {"_evaluation.csv", "_tourists.csv"})
                fs::copy_file(dir / ("baseline" + std::string(suffix)), dir / ("selected" + std::string(suffix)));
        } else selected_times = check(best->route, "selected");
        compare_routes(heldout, baseline_times, selected_times, dir);

        std::cout << "All training matrices match. Results: " << dir.string() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
