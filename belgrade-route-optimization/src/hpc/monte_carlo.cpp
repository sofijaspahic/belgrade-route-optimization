#include "monte_carlo.hpp"

#include "attraction_matrix.hpp"
#include "optimizer.hpp"
#include "parallel_runner.hpp"
#include "statistics.hpp"
#include "yaml.hpp"
#include <omp.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>

namespace hpc {
namespace {

namespace fs = std::filesystem;

FactorDistribution read_factor(const cm::YamlNode& node, FactorDistribution value) {
    return {node["cv"].num(value.cv), node["min"].num(value.minimum), node["max"].num(value.maximum)};
}

void require_known_keys(const cm::YamlNode& node, const std::set<std::string>& known, const std::string& section) {
    for (const auto& key : node.keys())
        if (!known.count(key)) throw std::invalid_argument("unknown key " + section + "." + key);
}

ScenarioModel read_model(const cm::YamlNode& node) {
    // A misspelled key would silently keep the default assumption.
    require_known_keys(node, {"demand_levels", "pedestrian_intensity", "vehicle_intensity", "walking_speed",
                              "vehicle_speed", "visit_duration"}, "monte_carlo.distributions");
    for (const auto& key : node.keys())
        if (key != "demand_levels") require_known_keys(node[key], {"cv", "min", "max"}, key);
    ScenarioModel model;
    const auto& levels = node["demand_levels"];
    if (!levels.keys().empty()) model.levels.clear();
    for (const auto& name : levels.keys()) {
        require_known_keys(levels[name], {"probability", "multiplier"}, "demand_levels." + name);
        model.levels.push_back({name, levels[name]["probability"].num(-1), levels[name]["multiplier"].num(-1)});
    }
    model.pedestrian_intensity = read_factor(node["pedestrian_intensity"], model.pedestrian_intensity);
    model.vehicle_intensity = read_factor(node["vehicle_intensity"], model.vehicle_intensity);
    model.walking_speed = read_factor(node["walking_speed"], model.walking_speed);
    model.vehicle_speed = read_factor(node["vehicle_speed"], model.vehicle_speed);
    model.visit_duration = read_factor(node["visit_duration"], model.visit_duration);
    require_valid_model(model);
    return model;
}

std::ofstream open_csv(const fs::path& path) {
    if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path.string());
    out.precision(12);
    return out;
}

void remove_old_matrices(const fs::path& folder) {
    if (!fs::is_directory(folder)) return;
    std::vector<fs::path> old;
    for (const auto& entry : fs::directory_iterator(folder))
        if (entry.path().extension() == ".csv" && entry.path().filename().string().rfind("seed_", 0) == 0)
            old.push_back(entry.path());
    for (const auto& path : old) fs::remove(path);
}

} // namespace

Experiment load_experiment(const cm::YamlNode& config, const fs::path& root) {
    Experiment experiment;
    experiment.name = config["name"].str("monte_carlo");
    experiment.model = read_model(config["monte_carlo"]["distributions"]);
    auto& sim = experiment.base;
    const auto& exec = config["execution"];
    require_known_keys(exec, {"profile","schedule","chunk","io","optimized"}, "execution");
    sim.profile_phases = exec["profile"].boolean(false);
    sim.reuse_step_storage = exec["optimized"].boolean(true);
    const auto schedule = exec["schedule"].str("dynamic");
    if (schedule == "static") experiment.schedule.policy = Policy::Static;
    else if (schedule == "guided") experiment.schedule.policy = Policy::Guided;
    else if (schedule != "dynamic") throw std::invalid_argument("unknown schedule");
    experiment.schedule.chunk = exec["chunk"].integer(schedule == "static" ? 0 : 1);
    if (schedule == "static" ? experiment.schedule.chunk != 0 : experiment.schedule.chunk < 1)
        throw std::invalid_argument("use chunk 0 for static and a positive chunk otherwise");
    const auto io = exec["io"].str("legacy");
    if (io == "export") experiment.io = MatrixIO::Export;
    else if (io == "memory") experiment.io = MatrixIO::Memory;
    else if (io != "legacy") throw std::invalid_argument("unknown matrix I/O mode");
    sim.scenario_name = experiment.name;

    const auto& simulation = config["simulation"];
    const auto& population = config["population"];
    sim.dt = simulation["time_step_seconds"].num(sim.dt);
    const double duration = simulation["duration_seconds"].num(-1);
    if (!(duration > 0)) throw std::invalid_argument("simulation.duration_seconds must be positive");
    sim.steps = static_cast<int>(std::ceil(duration / sim.dt));
    if (population["mode"].str("dynamic") != "dynamic")
        throw std::invalid_argument("Monte Carlo needs population.mode: dynamic (random arrivals)");
    sim.cars = population["cars"].integer(sim.cars);
    sim.bicycles = population["bicycles"].integer(sim.bicycles);
    sim.pedestrians = population["pedestrians"].integer(sim.pedestrians);
    sim.tourists = population["tourists"].integer(sim.tourists);
    const std::string demand = population["traffic_demand"].str("normal");
    sim.demand_multiplier = demand == "low" ? 0.65 : demand == "heavy" ? 1.6
                          : population["demand_multiplier"].num(1.0);
    const std::array<std::string, 4> modes{{"cars", "bicycles", "pedestrians", "tourists"}};
    for (std::size_t i = 0; i < modes.size(); ++i) {
        sim.arrival_rates_per_minute[i] = population["arrival_rates_per_minute"][modes[i]].num(0);
        const auto& speed = population["speed_mps"][modes[i]];
        auto& target = sim.speeds[i];
        target.mean_mps = speed["mean"].num(target.mean_mps);
        target.standard_deviation_mps = speed["stddev"].num(target.standard_deviation_mps);
        target.minimum_mps = speed["min"].num(target.minimum_mps);
        target.maximum_mps = speed["max"].num(target.maximum_mps);
        for (const double node : population["spawn_nodes"][modes[i]].nums())
            sim.spawn_nodes[i].push_back(static_cast<int>(node));
        for (const double node : population["destination_nodes"][modes[i]].nums())
            sim.destination_nodes[i].push_back(static_cast<int>(node));
    }

    const auto& lights = config["traffic_lights"];
    auto& plan = sim.signal_plan;
    plan.north_south_green_s = lights["north_south_green_seconds"].num(plan.north_south_green_s);
    plan.clearance_after_ns_s = lights["clearance_after_ns_seconds"].num(plan.clearance_after_ns_s);
    plan.east_west_green_s = lights["east_west_green_seconds"].num(plan.east_west_green_s);
    plan.clearance_after_ew_s = lights["clearance_after_ew_seconds"].num(plan.clearance_after_ew_s);
    plan.pedestrian_green_s = lights["pedestrian_green_seconds"].num(plan.pedestrian_green_s);
    plan.final_clearance_s = lights["final_clearance_seconds"].num(plan.final_clearance_s);
    plan.stagger_by_node = lights["stagger_by_node"].boolean(plan.stagger_by_node);

    const auto& itinerary = config["tourist_itinerary"];
    auto& tour = sim.tourist_itinerary;
    tour.start_name = itinerary["start"].str("");
    tour.attraction_names = itinerary["attractions"].strs();
    tour.end_name = itinerary["end"].str("");
    tour.default_visit_seconds = itinerary["visit_duration_seconds"].num(-1);
    tour.walking_speed_mps = sim.speeds[3].mean_mps;
    if (itinerary["mode"].str("walking") != "walking")
        throw std::invalid_argument("Monte Carlo supports only tourist_itinerary.mode: walking");
    if (itinerary["order"].str("predefined") != "predefined")
        throw std::invalid_argument("tourist_itinerary.order must be predefined");
    if (!itinerary["congestion_metrics"].str("").empty())
        throw std::invalid_argument("Monte Carlo scenarios produce congestion; remove congestion_metrics");
    // A tourist does not know the crowd of the scenario in advance.
    const std::string preference = itinerary["preference"].str("shortest_distance");
    if (preference == "shortest_distance") tour.preference = bg::RoutePreference::ShortestDistance;
    else if (preference == "shortest_time") tour.preference = bg::RoutePreference::ShortestTime;
    else throw std::invalid_argument("tourist_itinerary.preference must be shortest_distance or shortest_time");

    const auto& flow = config["pedestrian_flow"];
    auto& pedestrian = sim.pedestrian_flow;
    if (flow["model"].str("weidmann") != "weidmann")
        throw std::invalid_argument("pedestrian_flow.model must be weidmann");
    pedestrian.enabled = flow["enabled"].boolean(pedestrian.enabled);
    pedestrian.gamma = flow["gamma"].num(pedestrian.gamma);
    pedestrian.jam_density = flow["jam_density_per_m2"].num(pedestrian.jam_density);
    pedestrian.minimum_speed_factor = flow["minimum_speed_factor"].num(pedestrian.minimum_speed_factor);
    pedestrian.minimum_area_length_m = flow["minimum_area_length_m"].num(pedestrian.minimum_area_length_m);
    pedestrian.default_width_m = flow["default_width_m"].num(pedestrian.default_width_m);
    for (const auto& key : flow["width_m"].keys())
        pedestrian.width_by_highway[key] = flow["width_m"][key].num(-1);

    const auto& city = config["belgrade"];
    sim.route_templates_per_mode = city["route_templates_per_mode"].integer(sim.route_templates_per_mode);
    sim.center_lat = city["center_lat"].num(0);
    sim.center_lon = city["center_lon"].num(0);
    sim.center_radius_m = city["center_radius_m"].num(0);
    sim.network_options.pedestrians_ignore_oneway = city["pedestrians_ignore_oneway"].boolean(true);
    sim.background_routes_in_main_component = city["background_routes_in_main_component"].boolean(true);
    for (const double id : city["closed_edges"].nums()) sim.closed_edges.insert(static_cast<int>(id));

    sim.data_dir = (root / config["data"]["belgrade"].str("data/belgrade")).string();
    sim.attractions_path = (root / config["data"]["attractions"].str("data/belgrade/attractions.csv")).string();
    sim.congestion_snapshot_interval_s = config["metrics"]["snapshot_interval_seconds"].num(60);
    if (!(sim.congestion_snapshot_interval_s > 0))
        throw std::invalid_argument("metrics.snapshot_interval_seconds must be positive");
    return experiment;
}

ScenarioResult run_scenario(const bg::BelgradeNetwork& network, const Experiment& experiment,
                            const Scenario& scenario, const RunOptions& options) {
    const auto start = std::chrono::steady_clock::now();
    ScenarioResult result;
    result.thread_id = omp_get_thread_num();
    result.team_size = omp_get_num_threads();
    result.id = scenario.id;
    result.seed = scenario.simulator_seed;
    result.uniforms = scenario.uniforms;
    result.inputs = make_inputs(scenario.uniforms, experiment.base, experiment.model);

    const std::string label = "seed_" + std::to_string(scenario.simulator_seed);
    auto config = make_config(experiment.base, result.inputs, scenario.simulator_seed);
    if (options.save_snapshots)
        config.congestion_snapshots_path =
            (options.folder / "snapshots" / label / "congestion_snapshots.csv").string();
    using Clock = std::chrono::steady_clock;
    const auto since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now()-t).count(); };
    auto& timing = result.timing;
    if (config.profile_phases) timing.preparation = since(start);
    const auto simulation = bg::run_belgrade(network, config);
    if (config.profile_phases) {
        const auto& m = simulation.metrics;
        timing.initialization = m.initialization_seconds;
        timing.simulation = m.step_seconds;
        timing.delays = m.delay_seconds;
        timing.occupancy = m.occupancy_seconds;
        timing.crowd = m.crowd_seconds;
        timing.template_routes = m.route_seconds;
    }
    if (!simulation.safe())
        throw std::runtime_error("scenario " + label + " has a red-light violation or a vehicle overlap");

    result.tourists = config.tourists;
    if (options.keep_tourists) result.records = simulation.tourist_records;
    for (const auto& tourist : simulation.tourist_records) {
        if (!tourist.completed) continue;
        ++result.completed_tourists;
        result.tourist_travel_seconds += tourist.travel_seconds;
    }
    if (result.completed_tourists) result.tourist_travel_seconds /= result.completed_tourists;

    bg::RouteRequest request;
    request.mode = bg::Mode::Pedestrian;
    request.preference = bg::RoutePreference::CongestionAwareTime;
    request.walking_speed_mps = result.inputs.tourist_speed_mps;
    request.closed_edges = config.closed_edges;
    request.observed_delays = simulation.observed_delays[2];
    if (experiment.io != MatrixIO::Memory)
        result.matrix_path = options.folder / "matrices" / (label + ".csv");
    bg::MatrixValues direct;
    const auto matrix_start = config.profile_phases ? Clock::now() : Clock::time_point{};
    const auto report = bg::write_attraction_matrix(network, request, config.attractions_path, result.matrix_path,
        config.profile_phases, experiment.io == MatrixIO::Legacy ? nullptr : &direct, config.reuse_step_storage);
    result.missing = report.missing;
    if (config.profile_phases) {
        timing.matrix = since(matrix_start) - report.write_seconds;
        timing.matrix_routes = report.route_seconds;
        timing.write = report.write_seconds;
    }

    if (experiment.io == MatrixIO::Legacy) {
        const auto read_start = config.profile_phases ? Clock::now() : Clock::time_point{};
        auto loaded = load_scenarios({result.matrix_path.string()});
        result.places = std::move(loaded.places);
        result.seconds = std::move(loaded.times.front());
        if (config.profile_phases) timing.read = since(read_start);
    } else {
        result.places = std::move(direct.places);
        result.seconds = std::move(direct.seconds);
    }
    result.runtime_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return result;
}

std::vector<ScenarioResult> run_monte_carlo(const bg::BelgradeNetwork& network, const Experiment& experiment,
                                            const std::vector<Scenario>& scenarios, const RunOptions& options,
                                            int threads) {
    std::set<std::uint64_t> seeds;
    for (const auto& scenario : scenarios)
        if (!seeds.insert(scenario.simulator_seed).second)
            throw std::invalid_argument("simulator seeds must differ: they name the output files");
    // Created before the loop, so threads never race to create the same folder.
    if (experiment.io != MatrixIO::Memory) fs::create_directories(options.folder / "matrices");
    if (options.save_snapshots) fs::create_directories(options.folder / "snapshots");
    if (experiment.io != MatrixIO::Memory) remove_old_matrices(options.folder / "matrices");

    std::vector<ScenarioResult> results(scenarios.size());
    run_tasks(static_cast<int>(scenarios.size()), threads, [&](int i) {
        const auto index = static_cast<std::size_t>(i);
        results[index] = run_scenario(network, experiment, scenarios[index], options);
    },experiment.schedule);
    for (const auto& result : results)
        if (result.places != results.front().places) throw std::logic_error("attraction order differs between scenarios");
    return results;
}

std::vector<TravelTimeMatrix> matrices_of(const std::vector<ScenarioResult>& results) {
    std::vector<TravelTimeMatrix> matrices;
    for (const auto& result : results) matrices.push_back(result.seconds);
    return matrices;
}

bool same_results(const std::vector<ScenarioResult>& a, const std::vector<ScenarioResult>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
        return x.id == y.id && x.seed == y.seed && x.uniforms == y.uniforms && x.places == y.places &&
               x.seconds == y.seconds && x.missing == y.missing &&
               x.completed_tourists == y.completed_tourists &&
               x.tourist_travel_seconds == y.tourist_travel_seconds;
    });
}

void write_scenarios(const std::vector<ScenarioResult>& results, const ScenarioModel& model, const fs::path& path) {
    auto out = open_csv(path);
    out << "id,seed,demand_level,cars_per_min,bicycles_per_min,pedestrians_per_min,car_speed_mps,"
           "bicycle_speed_mps,pedestrian_speed_mps,tourist_speed_mps,visit_s,missing_routes,tourists,"
           "completed_tourists,tourist_travel_s,runtime_s,matrix";
    for (const auto& name : coordinate_names()) out << ',' << name;
    out << '\n';
    for (const auto& r : results) {
        const auto& in = r.inputs;
        out << r.id << ',' << r.seed << ',' << model.levels.at(in.level).name << ',' << in.cars_per_minute << ','
            << in.bicycles_per_minute << ',' << in.pedestrians_per_minute << ',' << in.car_speed_mps << ','
            << in.bicycle_speed_mps << ',' << in.pedestrian_speed_mps << ',' << in.tourist_speed_mps << ',';
        if (in.visit_seconds >= 0) out << in.visit_seconds;
        out << ',' << r.missing << ',' << r.tourists << ',' << r.completed_tourists << ',';
        if (r.completed_tourists) out << r.tourist_travel_seconds;
        out << ',' << r.runtime_seconds << ',';
        if (!r.matrix_path.empty()) out << "matrices/" << r.matrix_path.filename().string();
        for (const double u : r.uniforms) out << ',' << u;
        out << '\n';
    }
}

void write_leg_statistics(const std::vector<ScenarioResult>& results, const fs::path& path) {
    if (results.empty()) throw std::invalid_argument("expected at least one scenario");
    auto out = open_csv(path);
    out << "from_name,to_name,available,missing,mean_s,variance_s2,sd_s,min_s,p05_s,p25_s,median_s,p75_s,p95_s,"
           "max_s,ci95_low_s,ci95_high_s\n";
    // Undefined statistics stay empty, so they cannot be mistaken for 0.
    const auto cell = [&](double value) {
        out << ',';
        if (std::isfinite(value)) out << value;
    };
    const auto& places = results.front().places;
    for (std::size_t a = 0; a < places.size(); ++a)
        for (std::size_t b = 0; b < places.size(); ++b) {
            if (a == b) continue;
            std::vector<double> values;
            for (const auto& result : results) values.push_back(result.seconds[a][b]);
            const auto s = summarize_sample(values);
            out << places[a] << ',' << places[b] << ',' << s.count << ',' << s.missing;
            for (const double value : {s.mean, s.variance, s.standard_deviation, s.minimum, s.p05, s.p25, s.median,
                                       s.p75, s.p95, s.maximum, s.ci95_low, s.ci95_high})
                cell(value);
            out << '\n';
        }
}

} // namespace hpc
