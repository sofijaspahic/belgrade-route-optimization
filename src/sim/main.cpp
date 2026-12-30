// main.cpp — command line of the CrowdLess Belgrade pedestrian simulator.
//
//   crowdless run      configs/baseline.yaml      city simulation, writes results/outputs/<name>/
//   crowdless validate configs/validation_circle.yaml   our ORCA vs RVO2
//   crowdless bench    configs/bench.yaml         performance: agents x threads x engine
//   crowdless belgrade configs/belgrade_*.yaml    real Belgrade graph (writes run_summary.json)
//   crowdless matrix   configs/belgrade_*.yaml    attraction-to-attraction travel-time matrix
//
// Options: --threads N (OpenMP threads), --root DIR (project root, default "."),
//          --headless (belgrade: skip trajectories.csv)
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "city.hpp"
#include "belgrade_sim.hpp"
#include "attraction_matrix.hpp"
#include "simulation.hpp"
#include "validation.hpp"

using namespace cm;

namespace {

// --headless: do not write trajectories.csv (batch and benchmark runs).
bool g_headless = false;

int max_threads() {
#ifdef _OPENMP
    return omp_get_max_threads();
#else
    return 1;
#endif
}

void set_threads(int n) {
#ifdef _OPENMP
    if (n > 0) omp_set_num_threads(n);
#else
    (void)n;
#endif
}

std::string today() {
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", std::localtime(&t));
    return buf;
}

// Every run adds one row to results/eksperimenti.md (course rule: log every experiment).
void log_experiment(const std::string& root, const std::string& config, const std::string& routing,
                    const Summary& s, int threads) {
    std::string path = root + "/results/eksperimenti.md";
    bool fresh = !std::filesystem::exists(path);
    std::ofstream f(path, std::ios::app);
    if (fresh) {
        f << "# Experiments\n\n"
             "| date | config | routing | threads | spawned | finished | crowd delay mean [s] | crowd delay p95 [s] | "
             "detour [m] | max density [1/m2] | busiest street | ms/step | comment |\n"
             "|---|---|---|---|---|---|---|---|---|---|---|---|---|\n";
    }
    char row[512];
    std::snprintf(row, sizeof row, "| %s | %s | %s | %d | %d | %d | %.1f | %.1f | %.1f | %.2f | %s | %.3f |  |\n",
                  today().c_str(), config.c_str(), routing.c_str(), threads, s.spawned, s.finished, s.mean_delay_s,
                  s.p95_delay_s, s.mean_detour_m, s.max_density, s.busiest_street.c_str(), s.mean_step_ms);
    f << row;
}

int cmd_run(const std::string& cfg_path, const std::string& root) {
    YamlNode cfg = YamlNode::load_file(cfg_path);
    CitySim sim(cfg, root);
    std::string name = cfg["name"].str(std::filesystem::path(cfg_path).stem().string());
    std::printf("CrowdLess Belgrade — '%s', routing: %s, graph: %d nodes / %zu streets, %zu attractions, %d threads\n",
                name.c_str(), sim.routing().c_str(), sim.graph().size(), sim.graph().edges().size(),
                sim.pois().size(), max_threads());
    double next_print = 0;
    while (!sim.done()) {
        sim.step();
        if (sim.time() >= next_print && !sim.series().empty()) {
            const auto& s = sim.series().back();
            int h = static_cast<int>(sim.clock_s()) / 3600, m = (static_cast<int>(sim.clock_s()) % 3600) / 60;
            std::printf("  %02d:%02d  walking %5d  visiting %5d  done %5d  speed %.2f m/s  max density %.2f  "
                        "%.2f ms/step\n", h, m, s.walking, s.visiting, s.done, s.mean_speed, s.max_density, s.step_ms);
            next_print += 600;
        }
    }
    Summary s = sim.summary();
    std::string out = root + "/" + cfg["output"]["dir"].str("results/outputs/" + name);
    sim.write_outputs(out);
    std::printf("\nagents: %d spawned, %d finished\n", s.spawned, s.finished);
    std::printf("time lost to crowding: mean %.1f s, p95 %.1f s; detour %.1f m; mean trip %.1f min\n",
                s.mean_delay_s, s.p95_delay_s, s.mean_detour_m, s.mean_trip_min);
    std::printf("max street density %.2f /m2 (%s); %.3f ms per step\n", s.max_density, s.busiest_street.c_str(),
                s.mean_step_ms);
    std::printf("outputs: %s   (+ a row in results/eksperimenti.md)\n", out.c_str());
    log_experiment(root, cfg_path, sim.routing(), s, max_threads());
    return 0;
}

// Synthetic workload: n agents in a square at the given density, each walking to random goals.
double bench_once(Engine& e, int n, double density, int steps, uint64_t seed) {
    double side = std::sqrt(n / density);
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> U(0, side);
    std::vector<Vec2> goal(n);
    for (int i = 0; i < n; ++i) {
        e.add_agent({U(rng), U(rng)}, 0.25, 2.0);
        goal[i] = {U(rng), U(rng)};
    }
    e.finalize();
    double total = 0;
    for (int s = 0; s < steps; ++s) {
        for (int i = 0; i < n; ++i) {
            Vec2 d = goal[i] - e.position(i);
            if (abs_sq(d) < 1.0) { goal[i] = {U(rng), U(rng)}; d = goal[i] - e.position(i); }
            e.set_pref_velocity(i, normalize(d) * 1.3);
        }
        auto t0 = std::chrono::steady_clock::now();
        e.step();
        if (s >= steps / 5)   // skip warm-up
            total += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
    return total / (steps - steps / 5);
}

int cmd_bench(const std::string& cfg_path, const std::string& root) {
    YamlNode cfg = YamlNode::load_file(cfg_path);
    CrowdParams p = read_crowd_params(cfg["crowd"]);
    auto agents = cfg["bench"]["agents"].nums();
    auto threads = cfg["bench"]["threads"].nums();
    double density = cfg["bench"]["density"].num(0.5);
    int steps = cfg["bench"]["steps"].integer(200);
    bool with_brute = cfg["bench"]["brute_force_up_to"].num(0) > 0;
    double brute_max = cfg["bench"]["brute_force_up_to"].num(0);
    std::string out = root + "/" + cfg["output"]["dir"].str("results/outputs/bench");
    std::filesystem::create_directories(out);
    std::ofstream f(out + "/bench.csv");
    f << "engine,agents,threads,ms_per_step,speedup,efficiency\n";
    std::printf("%-16s %8s %8s %12s %9s %10s\n", "engine", "agents", "threads", "ms/step", "speedup", "efficiency");

    struct Variant { std::string name; bool rvo; bool brute; };
    std::vector<Variant> variants = {{"own_hash", false, false}};
    if (with_brute) variants.push_back({"own_bruteforce", false, true});
    if (rvo2_available()) variants.push_back({"rvo2", true, false});

    for (const auto& v : variants) {
        for (double na : agents) {
            int n = static_cast<int>(na);
            if (v.brute && n > brute_max) continue;
            double base = 0;
            for (double th : threads) {
                set_threads(static_cast<int>(th));
                CrowdParams q = p;
                q.brute_force = v.brute;
                auto e = v.rvo ? make_rvo2_engine(q) : make_own_engine(q);
                double ms = bench_once(*e, n, density, steps, 42);
                if (base == 0) base = ms;
                double sp = base / ms, eff = sp / th;
                f << v.name << ',' << n << ',' << th << ',' << ms << ',' << sp << ',' << eff << '\n';
                std::printf("%-16s %8d %8d %12.3f %9.2f %10.2f\n", v.name.c_str(), n, static_cast<int>(th), ms, sp, eff);
            }
        }
    }
    std::printf("written: %s/bench.csv\n", out.c_str());
    return 0;
}

int cmd_intersection(const std::string& cfg_path, const std::string& root) {
    YamlNode cfg = YamlNode::load_file(cfg_path);
    const YamlNode& section = cfg["intersection"];
    smart::SimulationConfig sim_cfg;
    sim_cfg.walkers = section["vulnerable_users"].integer(48);
    sim_cfg.cars = section["cars"].integer(20);
    sim_cfg.steps = section["max_steps"].integer(5000);
    sim_cfg.seed = static_cast<unsigned>(section["seed"].integer(42));
    sim_cfg.timeStep = static_cast<float>(section["time_step_seconds"].num(0.15));
    sim_cfg.csvStride = section["csv_stride"].integer(5);
    sim_cfg.stopWhenComplete = section["stop_when_complete"].boolean(true);

    const std::string relative_csv = cfg["output"]["trajectories"].str(
        "results/outputs/palata_nauke_intersection/trajectories.csv");
    sim_cfg.csvPath = (std::filesystem::path(root) / relative_csv).string();
    const auto parent = std::filesystem::path(sim_cfg.csvPath).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);

    std::printf("Smart Belgrade intersection — %d vulnerable users, %d cars, max %d steps\n",
                sim_cfg.walkers, sim_cfg.cars, sim_cfg.steps);
    const smart::SimulationResult result = smart::runSimulation(sim_cfg, &std::cout);
    const auto& m = result.metrics;
    std::printf("completed: %d/%d vulnerable users, %d/%d cars in %.2f s\n",
                m.completedPeople, sim_cfg.walkers, m.completedCars, sim_cfg.cars,
                result.simulatedSeconds);
    std::printf("violations: pedestrian red=%d, car red=%d, forbidden=%d, overlaps=%d\n",
                m.pedestrianRedViolations, m.carRedViolations, m.forbiddenAreaViolations,
                m.vulnerableOverlaps + m.carOverlaps + m.carVulnerableOverlaps);
    std::printf("trajectories: %s\n", sim_cfg.csvPath.c_str());
    if (!result.safe()) return 2;
    if (sim_cfg.stopWhenComplete &&
        (m.completedPeople != sim_cfg.walkers || m.completedCars != sim_cfg.cars)) return 3;
    return 0;
}

struct RunInfo {
    std::string summary_path;
    std::string congestion_policy = "none";
    std::string congestion_input;
    std::string congestion_source_seed;
    int congestion_edges = 0;
    double congestion_window_from = -1.0e30;
    double congestion_window_to = 1.0e30;
    double wall_seconds = 0;
};

std::string json_escape(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out;
}

std::string json_number(double value) {
    if (!std::isfinite(value)) return "null";
    std::ostringstream out;
    out.precision(10);
    out << value;
    return out.str();
}

// One machine-readable file per run, for batch/HPC aggregation (no stdout parsing).
void write_run_summary(const RunInfo& info, const bg::BelgradeConfig& sim, const bg::BelgradeResult& result) {
    if (info.summary_path.empty()) return;
    const std::filesystem::path path(info.summary_path);
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    std::ofstream out(info.summary_path);
    if (!out) throw std::runtime_error("cannot write " + info.summary_path);
    const auto& m = result.metrics;
    double tourist_travel = 0, tourist_wait = 0, remaining = 0;
    int completed = 0, incomplete = 0;
    for (const auto& record : result.tourist_records) {
        if (record.completed) { ++completed; tourist_travel += record.travel_seconds; tourist_wait += record.waiting_seconds; }
        else { ++incomplete; remaining += record.distance_remaining_m; }
    }
    auto counters = [&](const bg::AgentCounters& c) {
        return "{\"configured\": " + std::to_string(c.configured) + ", \"generated\": " + std::to_string(c.generated) +
               ", \"completed\": " + std::to_string(c.completed) + ", \"active_at_end\": " + std::to_string(c.active) +
               ", \"peak_active\": " + std::to_string(c.peak_active) + "}";
    };
    out << "{\n"
        << "  \"format_version\": 1,\n"
        << "  \"scenario\": \"" << json_escape(sim.scenario_name) << "\",\n"
        << "  \"seed\": " << sim.seed << ",\n"
        << "  \"threads\": " << max_threads() << ",\n"
        << "  \"dt_s\": " << json_number(sim.dt) << ",\n"
        << "  \"duration_s\": " << json_number(sim.steps * sim.dt) << ",\n"
        << "  \"pedestrian_flow_model\": \"" << (sim.pedestrian_flow.enabled ? "weidmann" : "off") << "\",\n"
        << "  \"pedestrians_ignore_oneway\": " << (sim.network_options.pedestrians_ignore_oneway ? "true" : "false") << ",\n"
        << "  \"network\": {\"nodes\": " << result.nodes << ", \"directed_edges\": " << result.directed_edges
        << ", \"signals\": " << result.signals << "},\n"
        << "  \"route_templates\": " << m.route_templates << ", \"failed_route_attempts\": " << m.invalid_routes << ",\n"
        << "  \"population\": {\"cars\": " << counters(m.cars) << ", \"bicycles\": " << counters(m.bicycles)
        << ", \"pedestrians\": " << counters(m.pedestrians) << ", \"tourists\": " << counters(m.tourists) << "},\n"
        << "  \"tourists\": {\"completed\": " << completed << ", \"incomplete\": " << incomplete
        << ", \"attractions_visited\": " << m.tourist_attractions_visited
        << ", \"mean_travel_s_completed\": " << json_number(completed ? tourist_travel / completed : 0)
        << ", \"mean_wait_s_completed\": " << json_number(completed ? tourist_wait / completed : 0)
        << ", \"mean_remaining_m_incomplete\": " << json_number(incomplete ? remaining / incomplete : 0) << "},\n"
        << "  \"delays_agent_s\": {\"total_wait\": " << json_number(m.total_wait_seconds)
        << ", \"signal\": " << json_number(m.signal_delay_seconds)
        << ", \"pedestrian_crowd_slowdown\": " << json_number(m.pedestrian_crowd_slowdown_agent_seconds) << "},\n"
        << "  \"safety\": {\"red_violations\": " << m.red_violations << ", \"vehicle_overlaps\": " << m.vehicle_overlaps << "},\n"
        << "  \"congestion_input\": {\"policy\": \"" << info.congestion_policy << "\", \"path\": \""
        << json_escape(info.congestion_input) << "\", \"edges\": " << info.congestion_edges
        << ", \"source_seed\": " << (info.congestion_source_seed.empty() ? "null" : info.congestion_source_seed)
        << ", \"window_s\": [" << json_number(info.congestion_window_from > -1.0e29 ? info.congestion_window_from : NAN)
        << ", " << json_number(info.congestion_window_to < 1.0e29 ? info.congestion_window_to : NAN) << "]},\n"
        << "  \"timing_s\": {\"load\": " << json_number(m.load_seconds) << ", \"routing\": " << json_number(m.route_seconds)
        << ", \"simulation\": " << json_number(m.simulation_seconds) << ", \"wall\": " << json_number(info.wall_seconds) << "}\n"
        << "}\n";
}

// Reads tourist_itinerary.congestion_metrics (if any) and enforces the
// train/evaluation policy against this run's seed.
std::unordered_map<int, bg::EdgeDelayObservation> load_congestion_input(
    const YamlNode& itinerary, const std::string& root, uint64_t seed, bg::Mode mode,
    const std::string& tourist_mode, RunInfo& info) {
    std::unordered_map<int, bg::EdgeDelayObservation> delays;
    const std::string congestion_input = itinerary["congestion_metrics"].str("");
    // historical (default): costs must come from a different run (another seed),
    //   i.e. a training run; using this run's own seed would show the router
    //   exactly the crowd it is about to meet.
    // oracle: explicitly allows the same seed, as a perfect-information upper
    //   bound that must be reported as such.
    const std::string congestion_policy = itinerary["congestion_input_policy"].str("historical");
    if (congestion_policy != "historical" && congestion_policy != "oracle")
        throw std::invalid_argument("tourist_itinerary.congestion_input_policy must be historical or oracle");
    info.congestion_policy = congestion_input.empty() ? "none" : congestion_policy;
    if (!congestion_input.empty()) {
        // Per-mode delay observations from a previous congestion_snapshots.csv.
        // Optional congestion_window_s: [from, to] restricts the time range used.
        const auto window = itinerary["congestion_window_s"].nums();
        const double from_s = window.size() >= 1 ? window[0] : -1.0e30;
        const double to_s = window.size() >= 2 ? window[1] : 1.0e30;
        const std::string input_path = (std::filesystem::path(root) / congestion_input).string();
        const bg::CongestionProvenance provenance = bg::read_congestion_provenance(input_path);
        if (provenance.found && provenance.seed == seed && congestion_policy == "historical")
            throw std::invalid_argument(
                "congestion input " + input_path + " was produced with the same seed (" +
                std::to_string(seed) + ") as this run, so routing would see this run's own future "
                "crowd. Produce it with a different (training) seed, or set "
                "tourist_itinerary.congestion_input_policy: oracle for a labelled perfect-information baseline");
        if (!provenance.found)
            std::printf("congestion input: WARNING provenance unknown (no %s.meta); "
                        "train/evaluation separation cannot be checked\n", input_path.c_str());
        delays = bg::load_congestion_delays(input_path, mode, from_s, to_s);
        std::printf("congestion input: %zu edges with observed %s delay from %s (policy=%s, source seed=%s)\n",
                    delays.size(), tourist_mode.c_str(), input_path.c_str(),
                    congestion_policy.c_str(),
                    provenance.found ? std::to_string(provenance.seed).c_str() : "unknown");
        info.congestion_input = input_path;
        info.congestion_edges = static_cast<int>(delays.size());
        info.congestion_source_seed = provenance.found ? std::to_string(provenance.seed) : "";
        info.congestion_window_from = from_s;
        info.congestion_window_to = to_s;
    }
    return delays;
}

int cmd_belgrade(const std::string& cfg_path, const std::string& root) {
    YamlNode cfg = YamlNode::load_file(cfg_path);
    const YamlNode& section = cfg["belgrade"];
    const YamlNode& population = cfg["population"];
    const YamlNode& simulation = cfg["simulation"];
    bg::BelgradeConfig sim;
    sim.scenario_name = cfg["name"].str("");
    sim.cars = population["cars"].integer(section["cars"].integer(500));
    sim.bicycles = population["bicycles"].integer(section["bicycles"].integer(100));
    sim.pedestrians = population["pedestrians"].integer(section["pedestrians"].integer(500));
    sim.tourists = population["tourists"].integer(section["tourists"].integer(0));
    sim.route_templates_per_mode = section["route_templates_per_mode"].integer(48);
    sim.dt = simulation["time_step_seconds"].num(section["time_step_seconds"].num(0.25));
    const double duration_seconds = simulation["duration_seconds"].num(-1);
    sim.steps = duration_seconds > 0 ? static_cast<int>(std::ceil(duration_seconds / sim.dt))
                                     : section["steps"].integer(1200);
    sim.csv_stride = section["csv_stride"].integer(4);
    sim.seed = static_cast<uint64_t>(simulation["seed"].integer(section["seed"].integer(42)));
    sim.population_mode = population["mode"].str("dynamic") == "initial"
                              ? bg::PopulationMode::Initial : bg::PopulationMode::Dynamic;
    const std::string demand = population["traffic_demand"].str("normal");
    sim.demand_multiplier = demand == "low" ? 0.65 : demand == "heavy" ? 1.6
                              : population["demand_multiplier"].num(1.0);
    const std::array<std::string, 4> population_names{{"cars", "bicycles", "pedestrians", "tourists"}};
    for (int i = 0; i < 4; ++i) {
        sim.arrival_rates_per_minute[i] = population["arrival_rates_per_minute"][population_names[i]].num(0);
        const auto& speed = population["speed_mps"][population_names[i]];
        sim.speeds[i].mean_mps = speed["mean"].num(sim.speeds[i].mean_mps);
        sim.speeds[i].standard_deviation_mps = speed["stddev"].num(sim.speeds[i].standard_deviation_mps);
        sim.speeds[i].minimum_mps = speed["min"].num(sim.speeds[i].minimum_mps);
        sim.speeds[i].maximum_mps = speed["max"].num(sim.speeds[i].maximum_mps);
        for (double node : population["spawn_nodes"][population_names[i]].nums())
            sim.spawn_nodes[i].push_back(static_cast<int>(node));
        for (double node : population["destination_nodes"][population_names[i]].nums())
            sim.destination_nodes[i].push_back(static_cast<int>(node));
    }
    const auto& lights = cfg["traffic_lights"];
    sim.signal_plan.north_south_green_s = lights["north_south_green_seconds"].num(25);
    sim.signal_plan.clearance_after_ns_s = lights["clearance_after_ns_seconds"].num(3);
    sim.signal_plan.east_west_green_s = lights["east_west_green_seconds"].num(25);
    sim.signal_plan.clearance_after_ew_s = lights["clearance_after_ew_seconds"].num(3);
    sim.signal_plan.pedestrian_green_s = lights["pedestrian_green_seconds"].num(13);
    sim.signal_plan.final_clearance_s = lights["final_clearance_seconds"].num(6);
    sim.signal_plan.stagger_by_node = lights["stagger_by_node"].boolean(true);
    const auto& itinerary = cfg["tourist_itinerary"];
    sim.tourist_itinerary.start_name = itinerary["start"].str("");
    sim.tourist_itinerary.attraction_names = itinerary["attractions"].strs();
    sim.tourist_itinerary.end_name = itinerary["end"].str("");
    const std::string tourist_mode = itinerary["mode"].str("walking");
    if (tourist_mode == "walking") sim.tourist_itinerary.mode = bg::Mode::Pedestrian;
    else if (tourist_mode == "cycling") sim.tourist_itinerary.mode = bg::Mode::Bicycle;
    else throw std::invalid_argument("tourist_itinerary.mode must be walking or cycling");
    const std::string preference = itinerary["preference"].str("shortest_distance");
    if (preference == "shortest_distance")
        sim.tourist_itinerary.preference = bg::RoutePreference::ShortestDistance;
    else if (preference == "shortest_time")
        sim.tourist_itinerary.preference = bg::RoutePreference::ShortestTime;
    else if (preference == "congestion_aware_time" || preference == "congestion_aware")
        sim.tourist_itinerary.preference = bg::RoutePreference::CongestionAwareTime;
    else throw std::invalid_argument("unknown tourist route preference: " + preference);
    const std::string order = itinerary["order"].str("predefined");
    if (order != "predefined")
        throw std::invalid_argument("only predefined tourist attraction order is implemented");
    sim.tourist_itinerary.predefined_order = true;
    sim.tourist_itinerary.walking_speed_mps = population["speed_mps"]["tourists"]["mean"].num(1.35);
    sim.tourist_itinerary.default_visit_seconds = itinerary["visit_duration_seconds"].num(-1);
    sim.network_options.pedestrians_ignore_oneway = section["pedestrians_ignore_oneway"].boolean(true);
    sim.background_routes_in_main_component =
        section["background_routes_in_main_component"].boolean(true);
    const auto& flow = cfg["pedestrian_flow"];
    sim.pedestrian_flow.enabled = flow["enabled"].boolean(true);
    const std::string flow_model = flow["model"].str("weidmann");
    if (flow_model != "weidmann")
        throw std::invalid_argument("pedestrian_flow.model must be weidmann");
    sim.pedestrian_flow.gamma = flow["gamma"].num(sim.pedestrian_flow.gamma);
    sim.pedestrian_flow.jam_density = flow["jam_density_per_m2"].num(sim.pedestrian_flow.jam_density);
    sim.pedestrian_flow.minimum_speed_factor =
        flow["minimum_speed_factor"].num(sim.pedestrian_flow.minimum_speed_factor);
    sim.pedestrian_flow.minimum_area_length_m =
        flow["minimum_area_length_m"].num(sim.pedestrian_flow.minimum_area_length_m);
    sim.pedestrian_flow.default_width_m = flow["default_width_m"].num(sim.pedestrian_flow.default_width_m);
    for (const auto& key : flow["width_m"].keys())
        sim.pedestrian_flow.width_by_highway[key] = flow["width_m"][key].num(-1);
    sim.center_lat = section["center_lat"].num(0);
    sim.center_lon = section["center_lon"].num(0);
    sim.center_radius_m = section["center_radius_m"].num(0);
    for (double id : section["closed_edges"].nums()) sim.closed_edges.insert(static_cast<int>(id));
    sim.data_dir = (std::filesystem::path(root) /
                    cfg["data"]["belgrade"].str("data/belgrade")).string();
    sim.csv_path = (std::filesystem::path(root) /
                    cfg["output"]["trajectories"].str(
                        "results/outputs/belgrade_full/trajectories.csv")).string();
    sim.edge_metrics_path = (std::filesystem::path(root) /
                    cfg["output"]["edge_metrics"].str(
                        "results/outputs/belgrade_full/edge_metrics.csv")).string();
    const std::string population_metrics = cfg["output"]["population_metrics"].str("");
    sim.population_metrics_path = population_metrics.empty()
        ? (std::filesystem::path(sim.csv_path).parent_path() / "population_metrics.csv").string()
        : (std::filesystem::path(root) / population_metrics).string();
    const std::string tourist_metrics = cfg["output"]["tourist_metrics"].str("");
    sim.tourist_metrics_path = tourist_metrics.empty()
        ? (std::filesystem::path(sim.csv_path).parent_path() / "tourist_metrics.csv").string()
        : (std::filesystem::path(root) / tourist_metrics).string();
    const std::string replay = cfg["output"]["replay"].str("");
    if (!replay.empty()) {
        if (sim.tourist_itinerary.mode != bg::Mode::Pedestrian || sim.tourists == 0)
            throw std::invalid_argument("replay requires walking tourists");
        const auto path = std::filesystem::path(root) / replay;
        if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
        sim.replay_path = path.string();
    }
    const std::string congestion_snapshots = cfg["output"]["congestion_snapshots"].str("");
    sim.congestion_snapshots_path = congestion_snapshots.empty()
        ? (std::filesystem::path(sim.csv_path).parent_path() / "congestion_snapshots.csv").string()
        : (std::filesystem::path(root) / congestion_snapshots).string();
    sim.congestion_snapshot_interval_s = cfg["metrics"]["snapshot_interval_seconds"].num(60);
    sim.attractions_path = (std::filesystem::path(root) /
                    cfg["data"]["attractions"].str("data/belgrade/attractions.csv")).string();
    RunInfo info;
    sim.tourist_itinerary.observed_delays =
        load_congestion_input(itinerary, root, sim.seed, sim.tourist_itinerary.mode, tourist_mode, info);
    const std::string run_summary = cfg["output"]["run_summary"].str("");
    info.summary_path = run_summary.empty()
        ? (std::filesystem::path(sim.population_metrics_path).parent_path() / "run_summary.json").string()
        : (std::filesystem::path(root) / run_summary).string();
    if (g_headless) {
        // Headless means that this run has no trajectory artifact.  Remove a
        // stale file from an earlier visual run in the same output directory,
        // otherwise users can accidentally visualize data from the wrong run.
        std::error_code removal_error;
        if (!sim.csv_path.empty()) std::filesystem::remove(sim.csv_path, removal_error);
        if (removal_error)
            throw std::runtime_error("cannot remove stale trajectories file: " +
                                     removal_error.message());
        sim.csv_path.clear();
    }
    std::printf("Smart Belgrade full-city simulation — cars=%d, bicycles=%d, pedestrians=%d, tourists=%d\n",
                sim.cars, sim.bicycles, sim.pedestrians, sim.tourists);
    std::printf("population=%s, demand=%s (%.2fx), duration=%.1f s, dt=%.3f s, seed=%llu\n",
                sim.population_mode == bg::PopulationMode::Initial ? "initial" : "dynamic",
                demand.c_str(), sim.demand_multiplier, sim.steps * sim.dt, sim.dt,
                static_cast<unsigned long long>(sim.seed));
    const auto wall_start = std::chrono::steady_clock::now();
    bg::BelgradeResult result = bg::run_belgrade(sim, &std::cout);
    info.wall_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall_start).count();
    std::printf("trajectories: %s\n", sim.csv_path.empty() ? "(headless, not written)" : sim.csv_path.c_str());
    write_run_summary(info, sim, result);
    std::printf("run summary: %s\n", info.summary_path.c_str());
    return result.safe() ? 0 : 2;
}

// Attraction-to-attraction travel-time matrix: the input an itinerary-order
// optimizer needs (one shortest/cheapest route per ordered pair). The routes
// are independent, so the pairs are computed in parallel with OpenMP on one
// shared read-only network.
int cmd_matrix(const std::string& cfg_path, const std::string& root) {
    YamlNode cfg = YamlNode::load_file(cfg_path);
    const YamlNode& section = cfg["belgrade"];
    const auto& itinerary = cfg["tourist_itinerary"];
    const uint64_t seed = static_cast<uint64_t>(cfg["simulation"]["seed"].integer(section["seed"].integer(42)));
    const std::string tourist_mode = itinerary["mode"].str("walking");
    bg::Mode mode;
    if (tourist_mode == "walking") mode = bg::Mode::Pedestrian;
    else if (tourist_mode == "cycling") mode = bg::Mode::Bicycle;
    else throw std::invalid_argument("tourist_itinerary.mode must be walking or cycling");
    const std::string preference_name = itinerary["preference"].str("shortest_distance");
    bg::RoutePreference preference;
    if (preference_name == "shortest_distance") preference = bg::RoutePreference::ShortestDistance;
    else if (preference_name == "shortest_time") preference = bg::RoutePreference::ShortestTime;
    else if (preference_name == "congestion_aware_time" || preference_name == "congestion_aware")
        preference = bg::RoutePreference::CongestionAwareTime;
    else throw std::invalid_argument("unknown tourist route preference: " + preference_name);

    RunInfo info;
    bg::RouteRequest base;
    base.mode = mode;
    base.walking_speed_mps = cfg.at("population.speed_mps.tourists.mean").num(1.35);
    base.preference = preference;
    base.observed_delays = load_congestion_input(itinerary, root, seed, mode, tourist_mode, info);
    if (preference == bg::RoutePreference::CongestionAwareTime && base.observed_delays.empty())
        throw std::invalid_argument("congestion-aware matrix requires tourist_itinerary.congestion_metrics");
    for (double id : section["closed_edges"].nums()) base.closed_edges.insert(static_cast<int>(id));

    bg::NetworkLoadOptions options;
    options.pedestrians_ignore_oneway = section["pedestrians_ignore_oneway"].boolean(true);
    const auto load_start = std::chrono::steady_clock::now();
    bg::BelgradeNetwork network;
    network.load((std::filesystem::path(root) / cfg["data"]["belgrade"].str("data/belgrade")).string(), options);
    const double load_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - load_start).count();

    const std::string catalog = (std::filesystem::path(root) /
        cfg["data"]["attractions"].str("data/belgrade/attractions.csv")).string();
    const std::string configured = cfg["output"]["matrix"].str("");
    const std::filesystem::path out_path = configured.empty()
        ? std::filesystem::path(root) / "results" / "outputs" / cfg["name"].str("matrix") / "attraction_matrix.csv"
        : std::filesystem::path(root) / configured;
    const auto report = bg::write_attraction_matrix(network, base, catalog, out_path);
    std::printf("matrix: %zu attractions, %zu routes (%d without a route), mode=%s, preference=%s, "
                "congestion policy=%s\n", report.places, report.routes, report.missing, tourist_mode.c_str(),
                preference_name.c_str(), info.congestion_policy.c_str());
    std::printf("timing: load=%.3f s, routes=%.3f s on %d threads\n", load_s, report.route_seconds, max_threads());
    std::printf("output: %s\n", out_path.string().c_str());
    return report.missing == 0 ? 0 : 3;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::puts("usage: crowdless run|intersection|belgrade|matrix|validate|bench <config.yaml> [--threads N] [--root DIR] [--headless]");
        return 1;
    }
    std::string cmd = argv[1], cfg = argv[2], root = ".";
    for (int i = 3; i < argc; ++i) {
        std::string k = argv[i];
        if (k == "--threads" && i + 1 < argc) set_threads(std::stoi(argv[++i]));
        else if (k == "--root" && i + 1 < argc) root = argv[++i];
        else if (k == "--headless") g_headless = true;
    }
    try {
        if (cmd == "run") return cmd_run(cfg, root);
        if (cmd == "intersection") return cmd_intersection(cfg, root);
        if (cmd == "belgrade") return cmd_belgrade(cfg, root);
        if (cmd == "matrix") return cmd_matrix(cfg, root);
        if (cmd == "validate") {
            YamlNode c = YamlNode::load_file(cfg);
            return validate_main(c, root + "/" + c["output"]["dir"].str("results/outputs/validation"));
        }
        if (cmd == "bench") return cmd_bench(cfg, root);
        std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
    }
    return 1;
}
