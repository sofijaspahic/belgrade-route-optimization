// Compare three sampling designs on the same fixed itinerary, using Nina's
// simulator and the same recorded matrices for weighted route optimization.
#include "experiment_io.hpp"
#include "parallel_runner.hpp"
#include "optimizer.hpp"
#include "yaml.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using namespace hpc;
namespace fs = std::filesystem;
using namespace hpc::experiment_io;

struct Design {
    std::vector<int> sizes;
    std::vector<double> bounds;
    int reps, threads, master;
    double deadline, lambda;
    std::string criterion;
    bool plain_only = false;
};


Design read_design(const cm::YamlNode& config, const Experiment& experiment, const char* override_threads) {
    const auto& c = config["comparison"];
    for (const auto& key : c.keys())
        if (key != "master_seed" && key != "replications" && key != "threads" &&
            key != "sample_sizes" && key != "boundaries" && key != "probabilities" && key != "plain_only")
            throw std::invalid_argument("unknown comparison key: " + key);
    const auto& mc = config["monte_carlo"];
    Design d;
    d.plain_only = c["plain_only"].boolean(false);
    d.master = integer(c["master_seed"].str(""));
    d.reps = integer(c["replications"].str(""));
    d.threads = override_threads ? integer(override_threads) :
        (!c.has("threads") || c["threads"].str("") == "auto" ? hardware_threads() : integer(c["threads"].str("")));
    d.deadline = mc["deadline_s"].num(-1);
    d.lambda = mc["lambda"].num(1);
    d.criterion = mc["criterion"].str("sd");
    parse_criterion(d.criterion);
    if (!std::isfinite(d.deadline) || d.deadline < 0 || !std::isfinite(d.lambda) || d.lambda < 0 ||
        experiment.base.tourists <= 0) throw std::invalid_argument("check deadline_s, lambda and tourists");

    d.bounds = read_bounds(c);
    for (const auto& value : c["sample_sizes"].strs()) {
        const int n = integer(value);
        if (n % 2 || (!d.sizes.empty() && n <= d.sizes.back()))
            throw std::invalid_argument("sample_sizes must increase and preserve whole antithetic pairs");
        d.sizes.push_back(n);
    }
    if (d.sizes.empty() || 3ULL * d.reps * d.sizes.back() > (1ULL << 32))
        throw std::invalid_argument("empty design or simulator seed range exhausted");
    sampling_plan(Sampling::Stratified, d.sizes.front(), d.bounds);
    sampling_plan(Sampling::Antithetic, d.sizes.front(), {});
    return d;
}

const std::array<std::string, 10> metrics{"mean_s", "variance_s2", "sd_s", "p_late", "individual_p_late",
    "expected_excess_s", "var95_s", "cvar95_s", "p_incomplete", "individual_p_incomplete"};

struct Summary {
    Moments time;
    std::array<Moments, metrics.size()> estimates;
};
using Table = std::map<int, std::array<Summary, 3>>;

void compare(const Table& table, const fs::path& folder) {
    auto out = csv(folder / "comparison.csv",
        "n,method,metric,replications,available,average,empirical_variance,mean_runtime_s,vrf,vr_percent,re");
    for (const auto& [n, row] : table) {
        for (std::size_t m = 0; m < names.size(); ++m) {
            const auto& s = row[m];
            if (!s.time.n) continue;
            for (std::size_t j = 0; j < metrics.size(); ++j) {
                const auto& x = s.estimates[j];
                const auto& base = row[0].estimates[j];
                const double a = base.n == row[0].time.n ? base.variance() : unavailable;
                const double b = x.n == s.time.n ? x.variance() : unavailable;
                out << n << ',' << names[m] << ',' << metrics[j] << ',' << s.time.n << ',' << x.n;
                field(out, x.n == s.time.n ? x.mean : unavailable);
                field(out, b);
                field(out, s.time.mean);
                field(out, b > 0 ? a/b : unavailable);
                field(out, a > 0 ? 100*(1-b/a) : unavailable);
                field(out, b > 0 ? (a/b) * row[0].time.mean / s.time.mean : unavailable);
                out << '\n';
            }
        }
    }
    out.close();
}

struct Reports : RawReports {
    std::ofstream estimates, strata, routes;
    explicit Reports(const fs::path& folder) : RawReports(folder) {
        std::string columns;
        columns = "method,rep,n,threads";
        for (const auto& name : metrics) columns += "," + name;
        estimates = csv(folder / "replications.csv", columns + ",estimator_variance_s2,se_s,ci95_low_s,ci95_high_s,"
            "generation_s,simulation_matrix_s,statistics_s,runtime_s,simulations_per_s");
        strata = csv(folder / "strata.csv",
            "method,rep,n,stratum_id,lower,upper,probability,count,weight,mean_s,sample_variance_s2,contribution_s2");
        routes = csv(folder / "routes.csv", "method,rep,n,criterion,lambda,solver,route,mean_s,p_late,var95_s,cvar95_s,objective_s");
    }
    void flush() {
        raw.flush(); tourists.flush(); estimates.flush(); strata.flush(); routes.flush();
    }
};


void optimize(std::ostream& out, const Design& d, const Experiment& experiment, const SamplingPlan& plan,
              const std::vector<ScenarioResult>& results, const std::string& key) {
    const auto& t = experiment.base.tourist_itinerary;
    const ScenarioSet set{results.front().places, matrices_of(results)};
    const auto problem = make_problem(set, t.start_name, t.attraction_names, t.end_name);
    OptimizerOptions options;
    options.criterion = parse_criterion(d.criterion);
    options.weights = plan.weights;
    options.timing_repetitions = 1;
    for (const auto& r : optimize_route(problem, set.times, d.lambda, options)) {
        out << key << ',' << results.size() << ',' << d.criterion << ',' << d.lambda << ',' << r.method << ',';
        for (std::size_t i = 0; i < r.route.size(); ++i)
            out << (i ? " > " : "") << set.places.at(r.route[i]);
        if (!r.score.feasible()) {
            out << ",,,,,\n";
            continue;
        }
        const auto check = evaluate_route(r.route, set.times, d.deadline, d.lambda, plan.weights, options.criterion);
        if (std::abs(check.objective - r.score.objective) > 1e-9 * std::max(1., check.objective))
            throw std::logic_error("weighted optimizer disagrees with evaluator");
        out << ',' << check.risk.mean << ',' << check.risk.deadline_probability << ',' << check.risk.var95
            << ',' << check.risk.cvar95 << ',' << check.objective << '\n';
    }
}

void run_series(const bg::BelgradeNetwork& network, const Experiment& experiment, const Design& d,
                const fs::path& folder, int m, int rep, Reports& out, Table& table) {
    const auto stream = 3ULL * rep + m;
    const auto base = std::uint64_t(d.master) << 32;
    const auto input = (base | stream) | (1ULL << 63);
    const auto seed = base + stream * d.sizes.back();
    const auto key = names[m] + "," + std::to_string(rep+1);
    const RunOptions options{folder / names[m] / std::to_string(rep+1), false, true};
    if (experiment.io != MatrixIO::Memory) fs::create_directories(options.folder / "matrices");

    std::vector<ScenarioResult> results;
    double generation = 0, simulation = 0;
    for (int n : d.sizes) {
        const int offset = static_cast<int>(results.size());
        const auto start = Clock::now();
        const auto plan = sampling_plan(methods[m], n, d.bounds);
        const auto block = draw_block(plan, input, seed, offset);
        generation += elapsed(start);

        const auto begin = Clock::now();
        simulate_block(network, experiment, options, block, d.threads, results);
        simulation += elapsed(begin);

        const auto stats_start = Clock::now();
        const auto x = estimate_tours(plan, results, d.deadline);
        const auto& r = x.risk;
        const std::array<double, metrics.size()> values{r.mean, r.variance, std::sqrt(r.variance),
            r.deadline_probability, x.individual_late, r.expected_excess, r.var95, r.cvar95,
            x.incomplete, x.individual_incomplete};
        const double statistics = elapsed(stats_start);
        const double runtime = generation + simulation + statistics;
        auto& summary = table[n][m];
        summary.time.add(runtime);
        out.estimates << key << ',' << n << ',' << d.threads;
        for (std::size_t j = 0; j < values.size(); ++j) {
            field(out.estimates, values[j]);
            if (std::isfinite(values[j])) summary.estimates[j].add(values[j]);
        }
        for (double v : {x.estimator_variance, x.se, x.low, x.high, generation, simulation,
                         statistics, runtime, n / runtime}) field(out.estimates, v);
        out.estimates << '\n';
        if (methods[m] == Sampling::Stratified) {
            for (std::size_t h = 0; h < plan.strata.size(); ++h) {
                const auto& s = plan.strata[h];
                const double w = s.probability;
                out.strata << key << ',' << n << ',' << h << ',' << s.lower << ',' << s.upper
                           << ',' << w << ',' << s.count << ',' << w/s.count;
                if (x.complete) {
                    const auto& stats = x.within[h];
                    field(out.strata, stats.mean);
                    field(out.strata, stats.variance());
                    field(out.strata, w*w*stats.variance()/stats.n);
                } else out.strata << ",,,";
                out.strata << '\n';
            }
        }
        if (n == d.sizes.back()) {
            write_raw(out, d.master, d.deadline, experiment, plan, results, key, input, folder);
            optimize(out.routes, d, experiment, plan, results, key);
        }
        std::cout << key << " n=" << n << " t=" << runtime << " s, incomplete=" << x.incomplete << std::endl;
    }
    out.flush();
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3 || argc > 4)
            throw std::invalid_argument("usage: compare_mc config.yaml NEW_OUTPUT_DIRECTORY [threads]");
        const auto yaml = cm::YamlNode::load_file(argv[1]);
        const auto experiment = load_experiment(yaml, ".");
        const auto design = read_design(yaml, experiment, argc == 4 ? argv[3] : nullptr);
        const fs::path folder = argv[2];
        if (!fs::create_directories(folder)) throw std::runtime_error("use a new output directory");
        fs::copy_file(argv[1], folder / "config.yaml");
        bg::BelgradeNetwork network;
        network.load(experiment.base.data_dir, experiment.base.network_options);
        Reports out(folder);
        Table table;
        for (int rep = 0; rep < design.reps; ++rep) {
            if (design.plain_only) {
                run_series(network, experiment, design, folder, 0, rep, out, table);
                continue;
            }
            for (int j = 0; j < 3; ++j)
                run_series(network, experiment, design, folder, (rep+j)%3, rep, out, table);
        }
        compare(table, folder);
        std::cout << "Results: " << folder.string() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
}
