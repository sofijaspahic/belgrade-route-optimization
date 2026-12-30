// tests.cpp — correctness checks.  Run:  ctest --test-dir build --output-on-failure
//                                   or:  ./build/crowdless_tests
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "city.hpp"
#include "belgrade_sim.hpp"
#include "validation.hpp"

using namespace cm;

static int failures = 0, checks = 0;
#define CHECK(cond, msg)                                                                   \
    do {                                                                                   \
        ++checks;                                                                          \
        if (cond) std::printf("  [ok]   %s\n", msg);                                       \
        else { std::printf("  [FAIL] %s  (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } \
    } while (0)

static void test_yaml() {
    std::puts("yaml");
    auto y = YamlNode::parse(
        "name: test   # comment\n"
        "sim:\n"
        "  start: \"10:00\"\n"
        "  seed: 7\n"
        "list: [1, 2.5, 3]\n"
        "entries:\n"
        "  - name: A\n"
        "    lat: 44.8\n"
        "  - name: B\n"
        "    lat: 44.9\n");
    CHECK(y["name"].str("") == "test", "scalar with trailing comment");
    CHECK(y.at("sim.start").str("") == "10:00", "quoted value inside a nested map");
    CHECK(y.at("sim.seed").integer(0) == 7, "integer");
    CHECK(y["list"].nums().size() == 3 && y["list"][1].num(0) == 2.5, "inline list");
    CHECK(y["entries"].size() == 2 && y["entries"][1]["name"].str("") == "B", "list of maps");
    CHECK(y["missing"]["x"].num(42) == 42, "missing key returns the default");

    cm::YamlNode inline_map = cm::YamlNode::parse(
        "speed: {mean: 1.5, stddev: 0, min: 1.2, max: 1.8}\n"
        "rates: {cars: 7.5, names: [a, b], nested: {x: 3}}\n");
    CHECK(inline_map["speed"]["mean"].num(0) == 1.5 && inline_map["speed"]["max"].num(0) == 1.8,
          "inline map values are read (not silently replaced by defaults)");
    CHECK(inline_map["rates"]["names"].strs().size() == 2 && inline_map["rates"]["nested"]["x"].num(0) == 3 &&
          inline_map["speed"].keys().size() == 4, "inline map with nested list and map");
}

static void test_linear_program() {
    std::puts("linear program");
    Vec2 r;
    std::vector<OrcaLine> none;
    linear_program2(none, 2.0, {1, 0.5}, false, &r);
    CHECK(norm(r - Vec2{1, 0.5}) < 1e-12, "no constraints -> preferred velocity");
    linear_program2(none, 1.0, {3, 4}, false, &r);
    CHECK(std::fabs(norm(r) - 1.0) < 1e-12, "preferred velocity is clipped to max speed");
    // one constraint: v.x <= 0.5  (line through (0.5, 0) pointing up; allowed side is the left)
    std::vector<OrcaLine> one = {{{0.5, 0}, {0, 1}}};
    linear_program2(one, 2.0, {1, 0.3}, false, &r);
    CHECK(std::fabs(r.x - 0.5) < 1e-12 && std::fabs(r.y - 0.3) < 1e-12, "projection onto a single half-plane");
}

static void test_head_on() {
    std::puts("two agents head-on");
    CrowdParams p;
    p.dt = 0.1;
    CrowdSim s(p);
    s.add_agent({-5, 0.01}, 0.25, 1.5);
    s.add_agent({5, -0.01}, 0.25, 1.5);
    double min_d = 1e9;
    for (int k = 0; k < 200; ++k) {
        s.set_pref_velocity(0, normalize(Vec2{5, 0} - s.position(0)) * 1.3);
        s.set_pref_velocity(1, normalize(Vec2{-5, 0} - s.position(1)) * 1.3);
        s.step();
        min_d = std::min(min_d, norm(s.position(0) - s.position(1)));
    }
    CHECK(min_d >= 0.5 - 1e-3, "they never overlap (distance >= sum of radii)");
    CHECK(norm(s.position(0) - Vec2{5, 0}) < 0.5 && norm(s.position(1) - Vec2{-5, 0}) < 0.5, "both reach their goals");
}

static void test_wall() {
    std::puts("wall");
    CrowdParams p;
    p.dt = 0.1;
    CrowdSim s(p);
    s.add_agent({0, 3}, 0.25, 1.5);
    s.add_wall({-10, 0}, {10, 0});
    double min_y = 1e9;
    for (int k = 0; k < 100; ++k) {
        s.set_pref_velocity(0, {0, -1.5});   // walks straight into the wall
        s.step();
        min_y = std::min(min_y, s.position(0).y);
    }
    CHECK(min_y >= 0.25 - 1e-6, "an agent pushing into a wall stops at the wall");
}

static void test_neighbors() {
    std::puts("spatial hash");
    CrowdParams p;
    p.neighbor_dist = 3;
    p.max_neighbors = 8;
    CrowdSim fast(p);
    p.brute_force = true;
    CrowdSim slow(p);
    std::mt19937_64 rng(3);
    std::uniform_real_distribution<double> U(-20, 20);
    for (int i = 0; i < 1500; ++i) {
        Vec2 q{U(rng), U(rng)};
        fast.add_agent(q, 0.25, 1.5);
        slow.add_agent(q, 0.25, 1.5);
    }
    fast.step();   // builds the hash (velocities are zero, positions do not change)
    slow.step();
    bool same = true;
    for (int i = 0; i < fast.size(); ++i) same &= fast.neighbors(i) == slow.neighbors(i);
    CHECK(same, "hash neighbors == brute-force neighbors for 1500 agents");
}

static void test_determinism() {
    std::puts("parallel determinism");
#ifdef _OPENMP
    auto run = [](int threads) {
        omp_set_num_threads(threads);
        CrowdParams p;
        CrowdSim s(p);
        std::mt19937_64 rng(11);
        std::uniform_real_distribution<double> U(0, 40);
        std::vector<Vec2> goal;
        for (int i = 0; i < 2000; ++i) { s.add_agent({U(rng), U(rng)}, 0.25, 1.8); goal.push_back({U(rng), U(rng)}); }
        for (int k = 0; k < 100; ++k) {
            for (int i = 0; i < s.size(); ++i) s.set_pref_velocity(i, normalize(goal[i] - s.position(i)) * 1.3);
            s.step();
        }
        return s.positions();
    };
    auto a = run(1), b = run(4);
    bool same = true;
    for (size_t i = 0; i < a.size(); ++i) same &= a[i].x == b[i].x && a[i].y == b[i].y;
    CHECK(same, "1 thread and 4 threads give bit-identical positions");
    omp_set_num_threads(omp_get_num_procs());
#else
    std::puts("  (skipped: built without OpenMP)");
#endif
}

static void test_rvo2_agreement() {
    std::puts("agreement with RVO2");
    if (!rvo2_available()) { std::puts("  (skipped: built without RVO2)"); return; }
    CrowdParams p;
    p.dt = 0.25; p.neighbor_dist = 15; p.max_neighbors = 10; p.time_horizon = 10; p.time_horizon_obst = 10;
    Agreement ag = lockstep_agreement(p, 12, 1500, 0.01);
    CHECK(ag.first_divergence_step < 0, "12 agents: same trajectories as RVO2 (within 1 cm)");
}

static void test_city() {
    std::puts("city (needs data/processed from src/prepare_data.py)");
    if (!std::filesystem::exists("data/processed/nodes.csv")) { std::puts("  (skipped: no data)"); return; }
    auto cfg = YamlNode::load_file("configs/baseline.yaml");
    CitySim sim(cfg, ".");
    for (int k = 0; k < 2400; ++k) sim.step();   // 10 minutes
    auto s = sim.summary();
    CHECK(s.spawned > 300, "agents are spawned (~50 per minute)");
    CHECK(s.finished > 0, "some agents finish their trips");
    bool on_graph = true;
    for (const auto& a : sim.agents())
        if (a.state == State::Walking) on_graph &= a.next_node >= 0 && a.next_node < sim.graph().size();
    CHECK(on_graph, "every walking agent has a valid next node");
    // routing: following next hops from any node reaches the target with the computed length
    Router r;
    std::vector<double> cost;
    for (const auto& e : sim.graph().edges()) cost.push_back(e.length);
    int target = sim.pois()[0].node;
    r.compute(sim.graph(), cost, {target});
    bool ok = true;
    for (int n = 0; n < sim.graph().size(); n += 7) {
        double len = 0;
        int cur = n, guard = 0;
        while (cur != target && guard++ < 100000) { len += cost[r.next_edge(0, cur)]; cur = r.next_node(0, cur); }
        // costs are stored as float (memory for a city-size graph): compare with a relative tolerance
        ok &= cur == target && std::fabs(len - r.cost(0, n)) <= 1e-4 * std::max(1.0, len);
    }
    CHECK(ok, "next-hop routes reach the target with the shortest-path length");
}

static void test_intersection_signal_cycle() {
    std::puts("city intersection signal cycle");
    CHECK(!intersection_pedestrian_green(20.0), "city pedestrians wait during vehicle green");
    CHECK(intersection_pedestrian_green(40.0), "city pedestrians move during pedestrian green");
    CHECK(!intersection_pedestrian_green(53.0), "city pedestrians stop during all-red clearance");
}

static void test_belgrade_signal_cycle() {
    std::puts("Belgrade signal cycle");
    bool ns = false, ew = false, ped = false, clearance = false, exclusive = true;
    for (int tick = 0; tick < 7500; ++tick) {
        auto state = bg::signal_state_at(tick * 0.01, 0);
        int green = static_cast<int>(state.north_south) + static_cast<int>(state.east_west) +
                    static_cast<int>(state.pedestrians);
        exclusive &= green <= 1;
        ns |= state.north_south; ew |= state.east_west; ped |= state.pedestrians;
        clearance |= green == 0;
    }
    CHECK(exclusive, "vehicle and pedestrian greens never overlap in the city model");
    CHECK(ns && ew && ped && clearance, "all city signal phases and clearance intervals occur");

    bg::SignalPlan custom;
    custom.north_south_green_s = 2; custom.clearance_after_ns_s = 1;
    custom.east_west_green_s = 3; custom.clearance_after_ew_s = 1;
    custom.pedestrian_green_s = 2; custom.final_clearance_s = 1;
    custom.stagger_by_node = false;
    CHECK(bg::signal_state_at(1.0, 99, custom).north_south, "custom north-south duration is loaded");
    CHECK(bg::signal_state_at(4.0, 99, custom).east_west, "custom east-west duration is loaded");
    CHECK(bg::signal_state_at(7.5, 99, custom).pedestrians, "custom pedestrian duration is loaded");
    auto custom_clearance = bg::signal_state_at(2.5, 99, custom);
    CHECK(!custom_clearance.north_south && !custom_clearance.east_west && !custom_clearance.pedestrians,
          "custom all-red clearance is respected");
}

static void test_belgrade_network_api() {
    std::puts("Belgrade multimodal network API");
    bg::BelgradeNetwork network;
    network.load("tests/data/network");
    // 6 canonical edges + 2 pedestrian contraflow edges (one-way cycleway and
    // one-way residential street allow walking in both directions).
    CHECK(network.node_count() == 5 && network.edge_count() == 8 && network.primary_edge_count() == 6 &&
          network.contraflow_edge_count() == 2, "small directed network loads");

    bg::RouteRequest car;
    car.source_node = 0; car.target_node = 3; car.mode = bg::Mode::Car;
    auto direct = network.request_route(car);
    CHECK(direct.found() && direct.edge_ids == std::vector<int>({0, 3}),
          "car uses the shortest car-only directed route");

    bg::RouteRequest pedestrian = car;
    pedestrian.mode = bg::Mode::Pedestrian;
    auto walking = network.request_route(pedestrian);
    CHECK(walking.found() && walking.edge_ids == std::vector<int>({1, 4}),
          "pedestrian uses only pedestrian-accessible connections");

    car.closed_edges.insert(0);
    auto detour = network.request_route(car);
    CHECK(detour.found() && detour.edge_ids == std::vector<int>({2, 5}),
          "a closed edge forces a valid alternative route");
    car.closed_edges.insert(2);
    CHECK(!network.request_route(car).found(), "inaccessible destination returns no route");

    bg::RouteRequest congestion = car;
    congestion.closed_edges.clear();
    congestion.preference = bg::RoutePreference::CongestionAwareTime;
    congestion.observed_travel_seconds[0] = 100.0;
    congestion.observed_travel_seconds[3] = 100.0;
    auto congestion_detour = network.request_route(congestion);
    CHECK(congestion_detour.found() && congestion_detour.edge_ids == std::vector<int>({2, 5}),
          "congestion-aware routing consumes observed edge travel costs");

    bg::RouteRequest reverse;
    reverse.source_node = 3; reverse.target_node = 0; reverse.mode = bg::Mode::Car;
    CHECK(!network.request_route(reverse).found(), "one-way direction is enforced");

    bg::RouteRequest walk_back = reverse;
    walk_back.mode = bg::Mode::Pedestrian;
    auto contraflow = network.request_route(walk_back);
    CHECK(contraflow.found() && contraflow.edge_ids == std::vector<int>({7, 6}) &&
          std::abs(contraflow.length_m - 195.0) < 1e-9 &&
          network.edge(7).pedestrian_contraflow && network.edge(7).allowed_modes == 4,
          "pedestrians may walk against a one-way street on contraflow edges");
    walk_back.closed_edges.insert(4);
    CHECK(!network.request_route(walk_back).found(),
          "closing a one-way street also closes its pedestrian contraflow");
    CHECK(network.edge(4).segment == network.edge(7).segment,
          "contraflow shares the physical segment of its street");

    bg::BelgradeNetwork strict;
    bg::NetworkLoadOptions vehicle_oneway;
    vehicle_oneway.pedestrians_ignore_oneway = false;
    strict.load("tests/data/network", vehicle_oneway);
    bg::RouteRequest strict_back = reverse;
    strict_back.mode = bg::Mode::Pedestrian;
    CHECK(strict.edge_count() == 6 && !strict.request_route(strict_back).found(),
          "pedestrians_ignore_oneway=false restores directional walking");
}

static void test_pedestrian_flow_model() {
    std::puts("pedestrian speed-density model (Weidmann)");
    CHECK(bg::weidmann_speed_factor(0.0, 1.913, 5.4) == 1.0, "empty walkway gives free speed");
    CHECK(std::abs(bg::weidmann_speed_factor(0.1, 1.913, 5.4) - 1.0) < 1e-5,
          "very low density is practically free flow");
    const double f1 = bg::weidmann_speed_factor(1.0, 1.913, 5.4);
    const double f2 = bg::weidmann_speed_factor(2.0, 1.913, 5.4);
    const double f3 = bg::weidmann_speed_factor(3.0, 1.913, 5.4);
    CHECK(f1 > f2 && f2 > f3 && f3 > 0, "speed factor strictly decreases with density");
    // Reference values of the published curve (v/v_free): 0.790 at 1/m2, 0.452 at 2/m2.
    CHECK(std::abs(f1 - 0.790) < 0.005 && std::abs(f2 - 0.452) < 0.005,
          "factor matches the Weidmann (1993) curve");
    CHECK(bg::weidmann_speed_factor(5.4, 1.913, 5.4, 0.05) == 0.05 &&
          bg::weidmann_speed_factor(9.0, 1.913, 5.4, 0.05) == 0.05,
          "at and above jam density the configured floor keeps people moving");
    bg::PedestrianFlowModel model;
    CHECK(bg::walkway_width_m("footway", model) == 2.0 && bg::walkway_width_m("unknown_class", model) == 3.0,
          "default walkway widths per highway class");
    model.width_by_highway["footway"] = 2.6;
    CHECK(bg::walkway_width_m("footway", model) == 2.6, "YAML width override is used");
}

static void test_intersection_transfer_and_itinerary() {
    std::puts("intersection transfer and tourist itinerary");
    bg::IntersectionTransferController controller;
    controller.begin_step();
    bg::IntersectionTransfer first{10, 7, 2, 3, bg::Mode::Car, 12.5};
    bg::IntersectionTransfer second{11, 7, 4, 5, bg::Mode::Bicycle, 12.5};
    CHECK(!controller.try_transfer(first, false), "red signal refuses an intersection transfer");
    CHECK(controller.try_transfer(first, true), "green signal accepts the first transfer");
    CHECK(!controller.try_transfer(second, true), "conflicting transfer cannot use the same node in one step");
    CHECK(controller.accepted().size() == 1 && controller.accepted()[0].agent_id == 10,
          "accepted transfer preserves the city agent identity");
    controller.begin_step();
    CHECK(controller.try_transfer(second, true), "reservation is released deterministically next step");
    for (bg::Mode mode : {bg::Mode::Car, bg::Mode::Bicycle, bg::Mode::Pedestrian}) {
        controller.begin_step();
        bg::IntersectionTransfer enter{42, 7, 1, 2, mode, 20.0};
        CHECK(controller.try_transfer(enter, true), "each transport mode enters the first detailed node");
        controller.begin_step();
        bg::IntersectionTransfer leave{42, 8, 2, 3, mode, 20.25};
        CHECK(controller.try_transfer(leave, true) && controller.accepted()[0].agent_id == 42,
              "agent identity and mode survive passage through two connected nodes");
    }

    bg::TouristItinerary itinerary{{3, 8, 13}};
    CHECK(!itinerary.visit(8), "tourist cannot skip the predefined visit order");
    CHECK(itinerary.visit(3) && itinerary.visit(8) && itinerary.visit(13) && itinerary.complete(),
          "tourist executes all attractions sequentially");
}

static std::string read_text(const std::filesystem::path& path);

static bg::BelgradeConfig tourist_test_config(const std::filesystem::path& temp, int steps) {
    bg::BelgradeConfig config;
    config.cars = 0; config.bicycles = 0; config.pedestrians = 0; config.tourists = 1;
    config.route_templates_per_mode = 1; config.steps = steps; config.dt = 0.25;
    config.csv_stride = 4; config.seed = 777; config.population_mode = bg::PopulationMode::Initial;
    config.data_dir = "tests/data/network";
    config.attractions_path = "tests/data/tourist_attractions.csv";
    config.tourist_itinerary.start_name = "Test Start";
    config.tourist_itinerary.attraction_names = {"Test First", "Test Second"};
    config.tourist_itinerary.default_visit_seconds = 0;
    config.speeds[3] = {2.0, 0.0, 2.0, 2.0};
    config.csv_path = (temp / "tourist.csv").string();
    config.edge_metrics_path = (temp / "tourist_edges.csv").string();
    config.population_metrics_path = (temp / "tourist_population.csv").string();
    config.tourist_metrics_path = (temp / "tourist_metrics.csv").string();
    config.congestion_snapshots_path = (temp / "tourist_snapshots.csv").string();
    config.congestion_snapshot_interval_s = 10;
    return config;
}

static void test_tourist_execution_and_snapshots() {
    std::puts("tourist multi-stop execution and temporal congestion snapshots");
    const auto temp = std::filesystem::temp_directory_path() / "smart_belgrade_tourist";
    std::filesystem::create_directories(temp);
    auto completed_config = tourist_test_config(temp, 700);
    const auto completed = bg::run_belgrade(completed_config);
    CHECK(completed.metrics.completed_tourists == 1 && completed.tourist_records.size() == 1,
          "a deterministic tourist completes a valid two-attraction itinerary");
    CHECK(completed.tourist_records[0].attractions_visited == 2 &&
          completed.tourist_records[0].completed && completed.tourist_records[0].incomplete_reason.empty(),
          "tourist attractions advance in order and completion is recorded");
    CHECK(completed.metrics.tourist_legs_completed == 2 &&
          completed.metrics.tourist_leg_travel_seconds > 0,
          "per-leg tourist travel metrics are measured");
    CHECK(!completed.congestion_snapshots.empty() &&
          completed.congestion_snapshots.front().interval_seconds == 10,
          "time-dependent edge snapshots use the configured interval");
    CHECK(read_text(temp / "tourist_metrics.csv").find("Test") == std::string::npos &&
          read_text(temp / "tourist_metrics.csv").find(",2,2,") != std::string::npos,
          "tourist CSV records visited and total attraction counts");

    auto cycling_config = tourist_test_config(temp, 700);
    cycling_config.tourist_itinerary.mode = bg::Mode::Bicycle;
    cycling_config.csv_path = (temp / "cycling.csv").string();
    cycling_config.tourist_metrics_path = (temp / "cycling_tourists.csv").string();
    const auto cycling = bg::run_belgrade(cycling_config);
    CHECK(cycling.metrics.completed_tourists == 1 &&
          cycling.tourist_records[0].mode == bg::Mode::Bicycle &&
          cycling.tourist_records[0].attractions_visited == 2,
          "cycling tourists use bicycle-compatible edges and execute attraction stops");

    auto partial_config = tourist_test_config(temp, 280);
    partial_config.csv_path = (temp / "partial.csv").string();
    partial_config.tourist_metrics_path = (temp / "partial_tourists.csv").string();
    const auto partial = bg::run_belgrade(partial_config);
    CHECK(partial.metrics.completed_tourists == 0 && partial.metrics.partial_tourists == 1,
          "simulation end is distinguished from a failed partially completed itinerary");
    CHECK(partial.tourist_records[0].incomplete_reason == "simulation_ended_with_partial_itinerary",
          "partial itinerary has a readable end-of-simulation reason");

    bool unreachable_rejected = false;
    try {
        auto inaccessible = tourist_test_config(temp, 100);
        inaccessible.closed_edges.insert(1);
        (void)bg::run_belgrade(inaccessible);
    } catch (const std::runtime_error&) {
        unreachable_rejected = true;
    }
    CHECK(unreachable_rejected, "an unreachable attraction is rejected instead of silently remapped");
    bool unknown_rejected = false;
    try {
        auto unknown = tourist_test_config(temp, 100);
        unknown.tourist_itinerary.attraction_names = {"Location That Does Not Exist"};
        (void)bg::run_belgrade(unknown);
    } catch (const std::runtime_error&) {
        unknown_rejected = true;
    }
    CHECK(unknown_rejected, "an unknown attraction name produces a readable configuration failure");
    std::filesystem::remove_all(temp);
}

static std::string read_text(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream content;
    content << input.rdbuf();
    return content.str();
}

static void test_congestion_delays_and_shared_network() {
    std::puts("congestion delay observations, shared network and headless output");
    const auto temp = std::filesystem::temp_directory_path() / "smart_belgrade_congestion";
    std::filesystem::create_directories(temp);

    // Delay observations steer congestion-aware routing; one noisy sample is damped.
    bg::BelgradeNetwork network;
    network.load("tests/data/network");
    bg::RouteRequest car;
    car.source_node = 0; car.target_node = 3; car.mode = bg::Mode::Car;
    car.preference = bg::RoutePreference::CongestionAwareTime;
    CHECK(network.request_route(car).edge_ids == std::vector<int>({0, 3}),
          "without observations congestion-aware routing uses free-flow time");
    car.observed_delays[0] = {120.0, 10};
    auto avoided = network.request_route(car);
    CHECK(avoided.edge_ids == std::vector<int>({2, 5}),
          "a well-observed delayed edge is avoided");
    CHECK(avoided.estimated_travel_seconds >= avoided.free_flow_seconds,
          "estimated travel time is never below free flow");
    car.observed_delays[0] = {120.0, 10};
    car.observed_delays[2] = {-50.0, 10};
    CHECK(network.request_route(car).estimated_travel_seconds >= network.request_route(car).free_flow_seconds,
          "negative mean delay cannot make an edge cheaper than free flow");
    car.observed_delays.clear();
    car.observed_delays[0] = {12.0, 1};
    car.delay_prior_samples = 1.0;
    bg::RouteRequest undamped = car;
    undamped.delay_prior_samples = 0.0;
    CHECK(network.request_route(car).estimated_travel_seconds <
              network.request_route(undamped).estimated_travel_seconds,
          "a single observation is shrunk toward free flow");

    // A visit is not traversal time of the following edge.
    auto config = tourist_test_config(temp, 1200);
    config.tourist_itinerary.default_visit_seconds = 100;
    config.csv_path.clear();  // headless
    const auto visited = bg::run_belgrade(config);
    CHECK(visited.metrics.completed_tourists == 1, "tourist with 100 s visits completes the itinerary");
    CHECK(!std::filesystem::exists(temp / "tourist.csv"), "empty csv_path writes no trajectory file");
    double max_delay = 0;
    int pedestrian_samples = 0;
    for (const auto& snapshot : visited.congestion_snapshots) {
        max_delay = std::max(max_delay, snapshot.pedestrian_delay_seconds);
        pedestrian_samples += snapshot.pedestrian_traversals;
    }
    CHECK(pedestrian_samples >= 2, "per-interval pedestrian traversals are recorded");
    CHECK(max_delay < 20.0, "visit duration does not leak into the next edge's delay");

    // The CSV round-trips into per-mode observations.
    const auto delays = bg::load_congestion_delays(config.congestion_snapshots_path, bg::Mode::Pedestrian);
    int loaded_samples = 0;
    for (const auto& item : delays) loaded_samples += item.second.samples;
    CHECK(loaded_samples == pedestrian_samples, "loaded pedestrian samples match the simulation");
    // The in-memory aggregation replaces the CSV in Monte Carlo runs.
    auto memory_config = config;
    memory_config.congestion_snapshots_path.clear();
    memory_config.keep_snapshots_in_memory = false;
    memory_config.collect_delays = true;
    const auto collected = bg::run_belgrade(network, memory_config);
    CHECK(collected.congestion_snapshots.empty() && collected.observed_delays[0].empty(),
          "collected delays need no snapshots and stay separated by mode");
    bool same_delays = !delays.empty() && collected.observed_delays[2].size() == delays.size();
    for (const auto& [edge, delay] : collected.observed_delays[2]) {
        const auto found = delays.find(edge);
        same_delays = same_delays && found != delays.end() && found->second.samples == delay.samples &&
            std::fabs(found->second.mean_delay_seconds - delay.mean_delay_seconds) < 1.0e-4;
    }
    CHECK(same_delays, "in-memory delays match the snapshot CSV");
    CHECK(bg::load_congestion_delays(config.congestion_snapshots_path, bg::Mode::Car).empty(),
          "observations are separated by mode (no cars in this scenario)");
    CHECK(bg::load_congestion_delays(config.congestion_snapshots_path, bg::Mode::Pedestrian, 1.0e6).empty(),
          "time window filters snapshot rows");
    bool reversed_window_rejected = false;
    try {
        (void)bg::load_congestion_delays(config.congestion_snapshots_path, bg::Mode::Pedestrian, 20, 10);
    } catch (const std::invalid_argument&) {
        reversed_window_rejected = true;
    }
    CHECK(reversed_window_rejected, "a reversed congestion time window is rejected");
    const auto invalid_metrics = temp / "invalid_snapshots.csv";
    {
        std::ofstream out(invalid_metrics);
        out << "time_s,edge_id,pedestrian_traversals,pedestrian_delay_s\n"
            << "60,0,1,2\n30,0,1,3\n";
    }
    bool unordered_rejected = false;
    try {
        (void)bg::load_congestion_delays(invalid_metrics.string(), bg::Mode::Pedestrian);
    } catch (const std::runtime_error&) {
        unordered_rejected = true;
    }
    CHECK(unordered_rejected, "unordered congestion timestamps are rejected");
    config.tourist_itinerary.preference = bg::RoutePreference::CongestionAwareTime;
    config.tourist_itinerary.observed_delays = delays;
    config.congestion_snapshots_path = (temp / "second_snapshots.csv").string();
    CHECK(bg::run_belgrade(config).metrics.completed_tourists == 1,
          "congestion-aware tourist routing runs on loaded delay observations");

    // One loaded network can be reused; results match a fresh load.
    bg::BelgradeConfig traffic;
    traffic.cars = 3; traffic.bicycles = 2; traffic.pedestrians = 3; traffic.tourists = 0;
    traffic.route_templates_per_mode = 3; traffic.steps = 80; traffic.seed = 4242;
    traffic.population_mode = bg::PopulationMode::Initial;
    traffic.data_dir = "tests/data/sim_network";
    traffic.csv_path.clear();
    traffic.edge_metrics_path = (temp / "fresh_edges.csv").string();
    traffic.population_metrics_path.clear();
    traffic.tourist_metrics_path.clear();
    traffic.congestion_snapshots_path.clear();
    (void)bg::run_belgrade(traffic);
    bg::BelgradeNetwork shared;
    shared.load(traffic.data_dir);
    traffic.edge_metrics_path = (temp / "shared_edges.csv").string();
    const auto reused = bg::run_belgrade(shared, traffic);
    (void)bg::run_belgrade(shared, traffic);
    CHECK(read_text(temp / "fresh_edges.csv") == read_text(temp / "shared_edges.csv"),
          "a shared preloaded network gives byte-identical results");
    CHECK(reused.metrics.load_seconds == 0, "shared-network runs do not reload the map");
    std::filesystem::remove_all(temp);
}

static void test_belgrade_reproducibility_and_metrics() {
    std::puts("Belgrade reproducibility and edge metrics");
    const auto temp = std::filesystem::temp_directory_path() / "smart_belgrade_determinism";
    std::filesystem::create_directories(temp);
    bg::BelgradeConfig config;
    config.cars = 3; config.bicycles = 2; config.pedestrians = 3; config.tourists = 0;
    config.route_templates_per_mode = 3; config.steps = 80; config.dt = 0.25;
    config.csv_stride = 4; config.seed = 12345;
    config.population_mode = bg::PopulationMode::Initial;
    config.data_dir = "tests/data/sim_network";
    config.csv_path = (temp / "first.csv").string();
    config.edge_metrics_path = (temp / "first_metrics.csv").string();
    config.population_metrics_path = (temp / "first_population.csv").string();
    bool unsafe_timestep_rejected = false;
    try {
        auto unsafe = config;
        unsafe.dt = 20.0;
        (void)bg::run_belgrade(unsafe);
    } catch (const std::invalid_argument&) {
        unsafe_timestep_rejected = true;
    }
    CHECK(unsafe_timestep_rejected, "unsafe 20 s integration timestep is rejected");
    auto boundary = config;
    boundary.dt = bg::kMaximumTimeStepSeconds;
    boundary.steps = 2;
    boundary.cars = 0; boundary.bicycles = 0; boundary.pedestrians = 0;
    boundary.csv_path.clear(); boundary.edge_metrics_path.clear();
    boundary.population_metrics_path.clear(); boundary.congestion_snapshots_path.clear();
    CHECK(bg::run_belgrade(boundary).safe(), "documented 0.50 s timestep boundary is accepted");
    const auto first = bg::run_belgrade(config);
    config.csv_path = (temp / "second.csv").string();
    config.edge_metrics_path = (temp / "second_metrics.csv").string();
    config.population_metrics_path = (temp / "second_population.csv").string();
    const auto second = bg::run_belgrade(config);
    CHECK(read_text(temp / "first.csv") == read_text(temp / "second.csv"),
          "fixed seed produces byte-identical multimodal trajectories");
    CHECK(read_text(temp / "first_metrics.csv") == read_text(temp / "second_metrics.csv"),
          "fixed seed produces byte-identical edge metrics");
    CHECK(read_text(temp / "first_population.csv") == read_text(temp / "second_population.csv"),
          "fixed seed produces byte-identical population accounting");
    CHECK(first.safe() && second.safe(), "small deterministic scenario has no red or overlap violation");
    CHECK(!first.edge_observations.empty(), "edge traversal, queue and waiting observations are exposed");
    const auto accounted = [](const bg::AgentCounters& c) {
        return c.generated == c.active + c.waiting_to_enter + c.removed && c.completed == c.removed;
    };
    CHECK(first.metrics.cars.generated == config.cars &&
          first.metrics.bicycles.generated == config.bicycles &&
          first.metrics.pedestrians.generated == config.pedestrians,
          "initial mode generates every configured agent at simulation start");
    CHECK(accounted(first.metrics.cars) && accounted(first.metrics.bicycles) &&
          accounted(first.metrics.pedestrians),
          "generated, active, waiting, completed and removed counters are conserved");

    config.population_mode = bg::PopulationMode::Dynamic;
    config.arrival_rates_per_minute = {{1.0e-9, 1.0e-9, 1.0e-9, 1.0e-9}};
    config.csv_path = (temp / "dynamic.csv").string();
    config.edge_metrics_path = (temp / "dynamic_metrics.csv").string();
    config.population_metrics_path = (temp / "dynamic_population.csv").string();
    const auto dynamic = bg::run_belgrade(config);
    CHECK(dynamic.metrics.cars.generated < config.cars &&
          dynamic.metrics.pedestrians.generated < config.pedestrians,
          "dynamic mode generates agents over time according to per-mode rates");
    std::filesystem::remove_all(temp);
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    test_yaml();
    test_linear_program();
    test_head_on();
    test_wall();
    test_neighbors();
    test_determinism();
    test_rvo2_agreement();
    test_intersection_signal_cycle();
    test_belgrade_signal_cycle();
    test_belgrade_network_api();
    test_pedestrian_flow_model();
    test_intersection_transfer_and_itinerary();
    test_tourist_execution_and_snapshots();
    test_belgrade_reproducibility_and_metrics();
    test_congestion_delays_and_shared_network();
    test_city();
    std::printf(failures ? "\n%d of %d checks FAILED\n" : "\nall %d checks passed\n", failures ? failures : checks,
                checks);
    return failures ? 1 : 0;
}
