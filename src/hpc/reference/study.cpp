#include "study.hpp"
#include "campaign_config.hpp"
#include "monte_carlo.hpp"
#include "parallel_runner.hpp"
#include "statistics.hpp"
#include "attraction_matrix.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <omp.h>
#include <sstream>
#include <numeric>

namespace {
using namespace hpc;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Delays = std::unordered_map<int, bg::EdgeDelayObservation>;

#include "../study_common.hpp"
struct ReferenceSampler {
    std::string columns() const { return ",u0,u1,u2,u3,u4,u5,u6"; }
    std::vector<Draw> inputs(int n, int input_seed, int seed, bool paired) const {
        std::mt19937_64 rng(input_seed);
        std::vector<Draw> points;
        for (int i = 0; i < n; ++i) {
            if (paired && i % 2) points.push_back(opposite(points.back(), seed + i));
            else points.push_back(draw(rng, seed + i));
        }
        return points;
    }
    bg::BelgradeConfig config(const bg::BelgradeConfig& base, const Draw& d) const {
        return generate_scenario(base, 0, d.inputs, d.seed).config;
    }
    void run(int n, int threads, const std::function<void(int)>& f) const { run_batch(n, threads, f); }
};
#include "../paired_experiment.hpp"
struct Plan {
    Route order;
    double score, gap;
};
Plan choose(const ItineraryProblem& problem, const std::vector<TravelTimeMatrix>& times, double lambda) {
    const auto cost = [&](const Route& r) { return score_route(r, times, lambda).objective; };
    const auto best = exact_search(problem, cost);
    if (!best.feasible()) throw std::runtime_error("no feasible route");
    auto stops = problem.stops;
    std::sort(stops.begin(), stops.end());
    double second = kInfeasible;
    do {
        Route order{problem.start};
        order.insert(order.end(), stops.begin(), stops.end());
        order.push_back(problem.end);
        if (order != best.route) second = std::min(second, cost(order));
    } while (std::next_permutation(stops.begin(), stops.end()));
    return {best.route, best.cost, second - best.cost};
}

std::string names(const ScenarioSet& places, const Route& order) {
    std::string s;
    for (auto i : order) s += (s.empty() ? "" : " > ") + places.places.at(i);
    return s;
}

struct Routes {
    ScenarioSet catalog;
    std::vector<int> nodes;
    double speed;
    Routes(const bg::BelgradeNetwork& network, const bg::BelgradeConfig& cfg, const fs::path& dir)
        : speed(cfg.speeds[3].mean_mps) {
        bg::RouteRequest request;
        request.walking_speed_mps = speed;
        request.preference = bg::RoutePreference::ShortestTime;
        const auto path = dir / "free_matrix.csv";
        bg::write_attraction_matrix(network, request, cfg.attractions_path, path);
        catalog = load_scenarios({path.string()});
        nodes.resize(catalog.places.size());
        std::ifstream file(path);
        std::string line;
        std::getline(file, line);
        while (std::getline(file, line)) {
            std::istringstream row(line);
            std::string value, name;
            for (int i = 0; i < 5; ++i) {
                std::getline(row, value, ',');
                if (i == 1) name = value;
            }
            nodes[catalog.index_of(name)] = std::stoi(value);
        }
    }
    bg::RouteRequest request(const Delays& delays) const {
        bg::RouteRequest req;
        req.preference = bg::RoutePreference::CongestionAwareTime;
        req.walking_speed_mps = speed;
        req.observed_delays = delays;
        return req;
    }
    bg::RoutePlan leg(const bg::BelgradeNetwork& network, bg::RouteRequest& req, size_t a, size_t b) const {
        req.source_node = nodes.at(a);
        req.target_node = nodes.at(b);
        auto plan = network.request_route(req);
        if (!plan.found()) throw std::runtime_error("missing route");
        return plan;
    }
    TravelTimeMatrix matrix(const bg::BelgradeNetwork& network, const ItineraryProblem& problem,
                            const Delays& delays) const {
        auto req = request(delays);
        auto t = catalog.times.front();
        auto places = problem.stops;
        places.push_back(problem.start);
        places.push_back(problem.end);
        for (auto a : places)
            for (auto b : places)
                if (a != b) t[a][b] = leg(network, req, a, b).estimated_travel_seconds;
        return t;
    }
};

struct Files {
    std::ofstream plans, coverage, edges, population, observations, matrices, outcomes, comparisons;
    explicit Files(const fs::path& dir)
        : plans(csv(dir / "plans.csv", "tour,level,templates,policy,score_s,gap_s,changed_vs_free,route")),
        coverage(csv(dir / "coverage.csv", "tour,level,templates,policy,length_m,observed_m,coverage_pct,edge_count,missing_edges,samples")),
        edges(csv(dir / "edges.csv", "tour,level,templates,policy,leg,edge_id,length_m,samples,free_fallback")),
        population(csv(dir / "population.csv", "tour,level,templates,seed,mode,rate_min,cap,generated,cap_reached,expected_arrivals")),
        observations(csv(dir / "delays.csv", "tour,level,templates,seed,edge_id,all_n,all_s,background_n,background_s")),
        matrices(csv(dir / "matrices.csv", "tour,level,templates,seed,policy,from,to,estimated_s")),
        outcomes(csv(dir / "outcomes.csv", "tour,level,templates,seed,policy,configured,generated,completed,incomplete,not_generated,late,mean_travel_s,mean_wait_s,late_fraction")),
        comparisons(csv(dir / "comparisons.csv", "tour,level,templates,policy,reference,metric,pairs,mean_difference,ci95_low,ci95_high")) {}
};
void coverage(const bg::BelgradeNetwork& network, const Routes& routes, const Delays& delays,
              const Route& order, const std::string& prefix, Files& out) {
    auto req = routes.request(delays);
    double total = 0, measured = 0;
    int edges = 0, missing = 0, samples = 0;
    for (size_t i = 1; i < order.size(); ++i) {
        const auto plan = routes.leg(network, req, order[i - 1], order[i]);
        for (int id : plan.edge_ids) {
            const double length = network.edge(id).length_m;
            const auto found = delays.find(id);
            const int n = found == delays.end() ? 0 : found->second.samples;
            ++edges;
            total += length;
            samples += n;
            if (n) measured += length;
            else ++missing;
            out.edges << prefix << ',' << i << ',' << id << ',' << length << ',' << n << ',' << (n == 0) << '\n';
        }
    }
    out.coverage << prefix << ',' << total << ',' << measured << ',' << 100 * measured / total
                 << ',' << edges << ',' << missing << ',' << samples << std::endl;
}

struct Training {
    ScenarioResult all{}, background{};
    bg::BelgradeMetrics metrics;
    TravelTimeMatrix with, without;
};
void record_training(const Training& train, const bg::BelgradeConfig& cfg, const Routes& routes,
                     const ItineraryProblem& problem, const std::string& prefix, Files& out) {
    const auto& m = train.metrics;
    const bg::AgentCounters agents[] = {m.cars, m.bicycles, m.pedestrians};
    const char* modes[] = {"car", "bike", "walk"};
    for (int i = 0; i < 3; ++i) {
        const auto& a = agents[i];
        const double rate = cfg.arrival_rates_per_minute[i];
        out.population << prefix << ',' << modes[i] << ',' << rate << ',' << a.configured << ',' << a.generated
                       << ',' << (a.configured == a.generated) << ',' << rate * cfg.dt * cfg.steps / 60 << '\n';
    }
    for (const auto& [id, d] : train.all.observed_delays) {
        const auto pos = train.background.observed_delays.find(id);
        const auto b = pos == train.background.observed_delays.end() ? bg::EdgeDelayObservation{} : pos->second;
        out.observations << prefix << ',' << id << ',' << d.samples << ',' << d.mean_delay_seconds
                         << ',' << b.samples << ',' << b.mean_delay_seconds << '\n';
    }
    auto stops = problem.stops;
    stops.push_back(problem.start);
    stops.push_back(problem.end);
    for (auto a : stops)
        for (auto b : stops)
            if (a != b) {
                const std::string leg = "," + routes.catalog.places[a] + "," + routes.catalog.places[b] + ",";
                out.matrices << prefix << ",all" << leg << train.with[a][b] << '\n'
                             << prefix << ",background" << leg << train.without[a][b] << '\n';
            }
}
void evaluate(const bg::BelgradeNetwork& network, const Routes& routes, bg::BelgradeConfig cfg,
              const Tour& tour, const std::vector<Plan>& plans, const Delays& pooled,
              int start, int count, int threads, const std::string& prefix, Files& out) {
    const std::string labels[] = {"free","all","background"};
    cfg.tourist_itinerary = tour.itinerary;
    cfg.tourist_itinerary.preference = bg::RoutePreference::CongestionAwareTime;
    cfg.tourist_itinerary.observed_delays = pooled;
    cfg.collect_delays = false;
    cfg.separate_tourist_delays = false;
    std::vector<std::vector<Outcome>> results;
    for (size_t p = 0; p < plans.size(); ++p) {
        const auto& order = plans[p].order;
        auto previous = std::find_if(plans.begin(), plans.begin() + p, [&](const Plan& other) {
            return other.order == order;
        });
        if (previous != plans.begin() + p) results.push_back(results[previous - plans.begin()]);
        else {
            cfg.tourist_itinerary.attraction_names.clear();
            for (size_t j = 1; j + 1 < order.size(); ++j)
                cfg.tourist_itinerary.attraction_names.push_back(routes.catalog.places[order[j]]);
            std::vector<Outcome> values(count);
            run_batch(count, std::min(count, threads), [&](int i) {
                auto current = cfg;
                current.seed = start + i;
                values[i] = outcome(simulate(network, current), tour.deadline);
            });
            results.push_back(std::move(values));
        }
        for (int i = 0; i < count; ++i) {
            const auto& o = results[p][i];
            out.outcomes << prefix << ',' << start + i << ',' << labels[p] << ',' << cfg.tourists << ','
                         << o.generated << ',' << o.completed << ',' << o.generated - o.completed << ','
                         << cfg.tourists - o.generated << ',' << o.late << ',';
            if (o.completed) out.outcomes << o.travel << ',' << o.waiting << ',' << double(o.late) / o.completed;
            else out.outcomes << ",,";
            out.outcomes << '\n';
        }
    }
    for (const auto& [p, ref] : {std::pair{1,0}, std::pair{2,0}, std::pair{1,2}}) {
        std::vector<double> differences[3];
        for (int i = 0; i < count; ++i) {
            const auto& a = results[p][i];
            const auto& b = results[ref][i];
            if (a.completed != cfg.tourists || b.completed != cfg.tourists) continue;
            differences[0].push_back(a.travel - b.travel);
            differences[1].push_back(a.waiting - b.waiting);
            differences[2].push_back(double(a.late - b.late) / cfg.tourists);
        }
        const char* metrics[] = {"travel_s","wait_s","late_fraction"};
        for (int j = 0; j < 3; ++j) {
            const auto& v = differences[j];
            out.comparisons << prefix << ',' << labels[p] << ',' << labels[ref] << ',' << metrics[j] << ',' << v.size();
            if (v.size() >= 2) {
                const auto s = describe(v);
                out.comparisons << ',' << s.mean << ',' << s.ci_low << ',' << s.ci_high;
            } else out.comparisons << ",,,";
            out.comparisons << std::endl;
        }
    }
}

void experiment(const bg::BelgradeNetwork& network, const Routes& routes, bg::BelgradeConfig cfg,
                const cm::YamlNode& c, const Tour& tour, const std::string& level, int threads, Files& out) {
    const int n = c["train_count"].integer(0), seed = c["train_seed"].integer(0);
    const int eval = c["evaluation_seed"].integer(0), count = c["evaluation_count"].integer(0);
    if (n < 2 || count < 2 || seed < 0 || eval < seed + n) throw std::invalid_argument("invalid seed ranges");
    const double lambda = c["lambda"].num(1);
    const auto& itinerary = tour.itinerary;
    const auto problem = make_problem(routes.catalog, itinerary.start_name, itinerary.attraction_names, itinerary.end_name);
    const auto prefix = tour.id + "," + level + "," + std::to_string(cfg.route_templates_per_mode);
    std::cout << "Training " << prefix << " (" << n << ")" << std::endl;
    cfg.collect_delays = true;
    cfg.separate_tourist_delays = true;
    cfg.tourist_itinerary = itinerary;
    std::vector<Training> training(n);
    run_batch(n, std::min(n, threads), [&](int i) {
        auto current = cfg;
        current.seed = seed + i;
        auto r = simulate(network, current);
        auto& t = training[i];
        t.metrics = r.metrics;
        t.all.observed_delays = std::move(r.observed_delays[2]);
        t.background.observed_delays = std::move(r.background_walking_delays);
        if (t.background.observed_delays.empty()) throw std::runtime_error("no background data");
        t.with = routes.matrix(network, problem, t.all.observed_delays);
        t.without = routes.matrix(network, problem, t.background.observed_delays);
    });
    std::vector<TravelTimeMatrix> with, without;
    std::vector<ScenarioResult> all, background;
    for (int i = 0; i < n; ++i) {
        auto& t = training[i];
        record_training(t, cfg, routes, problem, prefix + "," + std::to_string(seed + i), out);
        with.push_back(std::move(t.with));
        without.push_back(std::move(t.without));
        all.push_back(std::move(t.all));
        background.push_back(std::move(t.background));
    }
    out.population.flush();
    out.observations.flush();
    out.matrices.flush();
    const auto pooled = pool_delays(background);
    const auto all_pooled = pool_delays(all);
    const std::vector<Plan> plans{choose(problem, routes.catalog.times, lambda),
                                  choose(problem, with, lambda), choose(problem, without, lambda)};
    const std::string labels[] = {"free","all","background"};
    for (int i = 0; i < 3; ++i) {
        const auto& plan = plans[i];
        const std::string key = prefix + "," + labels[i];
        out.plans << key << ',' << plan.score << ',' << plan.gap << ',' << (plan.order != plans[0].order)
                  << ',' << names(routes.catalog, plan.order) << std::endl;
        coverage(network, routes, pooled, plan.order, key, out);
    }
    coverage(network, routes, all_pooled, plans[1].order, prefix + ",all_including_tourists", out);
    std::cout << "Evaluation " << prefix << " (" << count << ")" << std::endl;
    evaluate(network, routes, cfg, tour, plans, pooled, eval, count, threads, prefix, out);
    out.outcomes.flush();
    out.edges.flush();
}

void route_study(const bg::BelgradeNetwork& network, const bg::BelgradeConfig& base,
                 const cm::YamlNode& c, const fs::path& dir, int threads) {
    const Routes routes(network, base, dir);
    const auto factors = c["factors"].nums();
    if (factors.size() != 3) throw std::invalid_argument("expected 3 levels");
    const std::string levels[] = {"low","medium","high"};
    Files out(dir);
    for (const auto& id : c["tours"].keys()) {
        const auto tour = read_tour(c, base, id);
        for (int i = 0; i < 3; ++i) {
            auto cfg = base;
            for (int j = 0; j < 3; ++j) cfg.arrival_rates_per_minute[j] *= factors[i];
            experiment(network, routes, cfg, c, tour, levels[i], threads, out);
        }
        auto cfg = base;
        cfg.route_templates_per_mode = c["test_templates"].integer(96);
        experiment(network, routes, cfg, c, tour, "medium", threads, out);
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 4) throw std::invalid_argument("usage: study config.yaml routes|mc output_directory");
        const auto yaml = cm::YamlNode::load_file(argv[1]);
        auto base = read_base(yaml);
        base.csv_path.clear();
        base.edge_metrics_path.clear();
        base.population_metrics_path.clear();
        base.tourist_metrics_path.clear();
        base.congestion_snapshots_path.clear();
        base.keep_snapshots_in_memory = false;
        const auto& c = yaml["study"];
        const int workers = std::min(omp_get_num_procs(), c["threads"].integer(8));
        if (workers < 1) throw std::invalid_argument("invalid threads");
        omp_set_dynamic(0);
        omp_set_max_active_levels(1);
        omp_set_num_threads(1);
        const fs::path dir = argv[3];
        if (!fs::create_directories(dir)) throw std::runtime_error("use a new output directory");
        fs::copy_file(argv[1], dir / "config.yaml");
        bg::BelgradeNetwork network;
        network.load(base.data_dir, base.network_options);
        std::cout << "Nodes " << network.node_count() << ", workers " << workers << std::endl;
        const std::string mode = argv[2];
        if (mode == "mc") monte_carlo(network, base, c, dir, workers, ReferenceSampler{});
        else if (mode == "routes") route_study(network, base, c, dir, workers);
        else throw std::invalid_argument("invalid mode");
        std::cout << "Ready: " << dir.string() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
