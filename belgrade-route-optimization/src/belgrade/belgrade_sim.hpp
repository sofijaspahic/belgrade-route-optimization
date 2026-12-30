#pragma once

#include <array>
#include <cstdint>
#include <iosfwd>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "crowd.hpp"
#include "geometry.hpp"

namespace bg {

inline constexpr double kMinimumTimeStepSeconds = 0.05;
inline constexpr double kMaximumTimeStepSeconds = 0.50;

enum class Mode : uint8_t { Car = 1, Bicycle = 2, Pedestrian = 4 };
enum class PopulationMode : uint8_t { Initial, Dynamic };
enum class RoutePreference : uint8_t { ShortestDistance, ShortestTime, CongestionAwareTime };

struct SpeedDistribution {
    double mean_mps = 1;
    double standard_deviation_mps = 0.1;
    double minimum_mps = 0.1;
    double maximum_mps = 50;
};

struct SignalPlan {
    double north_south_green_s = 25;
    double clearance_after_ns_s = 3;
    double east_west_green_s = 25;
    double clearance_after_ew_s = 3;
    double pedestrian_green_s = 13;
    double final_clearance_s = 6;
    bool stagger_by_node = true;
};

struct AgentCounters {
    int configured = 0;
    int generated = 0;
    int active = 0;
    int waiting_to_enter = 0;
    int peak_active = 0;
    int completed = 0;
    int removed = 0;
};

struct NetworkNode {
    cm::Vec2 position;
    bool signal = false;
    bool crossing = false;
};

struct NetworkEdge {
    int id = -1;
    int source_segment_id = -1;
    // Dense index of the physical street/walkway segment (one roads.csv row).
    // Both travel directions and a pedestrian contraflow edge share it, so
    // pedestrian density counts everybody on the same piece of sidewalk.
    int segment = -1;
    int from = -1;
    int to = -1;
    double length_m = 0;
    double speed_mps = 0;
    uint8_t allowed_modes = 0;
    int lanes = 1;
    // Index into BelgradeNetwork::highway_classes() (OSM highway tag).
    uint16_t highway = 0;
    // True for the reverse pedestrian edge that is added to a one-way street:
    // OSM oneway=* restricts vehicles, not people walking on the sidewalk.
    bool pedestrian_contraflow = false;
    // For a contraflow edge: the canonical edge of the same one-way street.
    int twin = -1;
};

struct NetworkLoadOptions {
    // OSM semantics: oneway applies to vehicles. Pedestrians may walk both ways
    // along one-way streets, except on explicitly one-way pedestrian ways
    // (footway/path/steps/pedestrian/corridor), which stay directional.
    bool pedestrians_ignore_oneway = true;
};

// Congestion delay observed in a previous/current simulation for one edge and
// one mode: mean extra seconds per traversal beyond each agent's own free-flow
// time (includes signal waits, queues and crowd slowdown), and sample count.
struct EdgeDelayObservation {
    double mean_delay_seconds = 0;
    int samples = 0;
};

struct RouteRequest {
    int source_node = -1;
    int target_node = -1;
    Mode mode = Mode::Pedestrian;
    RoutePreference preference = RoutePreference::ShortestDistance;
    std::unordered_set<int> closed_edges;
    // Optional observations from a previous/current congestion snapshot.
    // Values are complete observed traversal costs in seconds per edge.
    std::unordered_map<int, double> observed_travel_seconds;
    // Preferred input for CongestionAwareTime: per-edge delay for this mode.
    // Cost = free-flow + n/(n+k) * mean_delay (k = delay_prior_samples), so a
    // single noisy observation does not dominate the route choice.
    std::unordered_map<int, EdgeDelayObservation> observed_delays;
    double delay_prior_samples = 1.0;
    double walking_speed_mps = 1.35;
};

struct RoutePlan {
    std::vector<int> edge_ids;
    double length_m = 0;
    double free_flow_seconds = 0;
    double estimated_travel_seconds = 0;
    bool found() const { return !edge_ids.empty(); }
};

// Stable network/routing interface intended for future tourist optimizers.
//
// Edge ids: ids 0 .. primary_edge_count()-1 are the canonical CSR order of the
// roads.csv rows (unchanged from earlier versions, so stored congestion files
// and closed_edges lists stay valid). Pedestrian contraflow edges follow them.
// A loaded network is read-only and may be shared by concurrent simulations.
class BelgradeNetwork {
public:
    void load(const std::string& directory, const NetworkLoadOptions& options = {});
    int node_count() const { return static_cast<int>(nodes_.size()); }
    int edge_count() const { return static_cast<int>(edges_.size()); }
    int primary_edge_count() const { return primary_edges_; }
    int contraflow_edge_count() const { return edge_count() - primary_edges_; }
    int segment_count() const { return segments_; }
    int signal_count() const { return signals_; }
    const NetworkNode& node(int id) const;
    const NetworkEdge& edge(int id) const;
    const std::vector<std::string>& highway_classes() const { return highway_classes_; }
    const std::vector<int>& candidates(Mode mode) const;
    RoutePlan request_route(const RouteRequest& request) const;
    RoutePlan request_route(const RouteRequest& costs, int source, int target) const;
    // Nearest node usable by the mode. With main_component_only, only nodes of
    // the mode's largest strongly connected component are considered, so any
    // two snapped locations are mutually reachable (no tiny OSM islands).
    int nearest_node(const cm::Vec2& position, Mode mode,
                     double maximum_distance_m = 1.0e30,
                     bool main_component_only = false) const;
    bool in_main_component(int node_id, Mode mode) const;
    int main_component_size(Mode mode) const { return main_component_size_[mode_index(mode)]; }
    // Calls f(edge) for every edge leaving node u (canonical and contraflow).
    template <class F>
    void for_each_out_edge(int u, F&& f) const {
        for (int k = start_[u]; k < start_[u + 1]; ++k) f(edges_[static_cast<size_t>(k)]);
        if (!contraflow_start_.empty())
            for (int k = contraflow_start_[u]; k < contraflow_start_[u + 1]; ++k)
                f(edges_[static_cast<size_t>(primary_edges_ + k)]);
    }

private:
    static int mode_index(Mode mode);
    double heuristic(int a, int b) const;
    void compute_main_components();
    std::vector<NetworkNode> nodes_;
    std::vector<NetworkEdge> edges_;
    std::vector<int> start_;
    std::vector<int> contraflow_start_;
    std::vector<int> candidates_[3];
    std::vector<uint8_t> main_component_[3];
    int main_component_size_[3] = {0, 0, 0};
    std::vector<std::string> highway_classes_;
    int primary_edges_ = 0;
    int segments_ = 0;
    int signals_ = 0;
};

// Pedestrian speed-density relation (fundamental diagram).
//
// Each step, the number of people walking on a physical segment is divided by
// its walkable area (length x assumed walkway width by OSM highway class).
// The preferred walking speed is multiplied by the Weidmann (1993) factor
//   f(rho) = 1 - exp(-gamma * (1/rho - 1/rho_jam)),
// gamma = 1.913 m^-2, rho_jam = 5.4 persons/m^2 (free speed at f = 1).
// ORCA still resolves local collisions; this adds the missing link between
// crowding and walking speed. Widths are modelling assumptions, not
// measurements, and can be overridden per highway class in YAML.
struct PedestrianFlowModel {
    bool enabled = true;
    double gamma = 1.913;
    double jam_density = 5.4;
    // Lower bound of the factor, so an overfull segment still drains slowly
    // instead of freezing forever (no hard capacity/admission control).
    double minimum_speed_factor = 0.05;
    // Very short OSM pieces (1-2 m) are treated as at least this long, so a
    // single person does not count as a dense crowd.
    double minimum_area_length_m = 5.0;
    double default_width_m = 3.0;
    std::unordered_map<std::string, double> width_by_highway;  // overrides defaults
};

double weidmann_speed_factor(double density_per_m2, double gamma, double jam_density,
                             double minimum_factor = 0.0);
// Assumed walkable width [m] per OSM highway class (both sidewalks for streets).
std::unordered_map<std::string, double> default_walkway_widths();
double walkway_width_m(const std::string& highway_class, const PedestrianFlowModel& model);

struct EdgeObservation {
    int edge_id = -1;
    int from = -1;
    int to = -1;
    double length_m = 0;
    uint8_t allowed_modes = 0;
    int completed_traversals = 0;
    int car_traversals = 0;
    int bicycle_traversals = 0;
    int pedestrian_traversals = 0;
    double mean_traversal_seconds = 0;
    double total_wait_seconds = 0;
    int maximum_occupancy = 0;
    int maximum_queue = 0;
    bool closed = false;
};

struct TouristItinerary {
    std::vector<int> attraction_nodes;
    size_t next_visit = 0;
    double travel_seconds = 0;
    double waiting_seconds = 0;
    bool visit(int node_id);
    bool complete() const { return next_visit >= attraction_nodes.size(); }
};

struct TouristItineraryConfig {
    std::string start_name;
    std::vector<std::string> attraction_names;
    std::string end_name;
    Mode mode = Mode::Pedestrian;
    RoutePreference preference = RoutePreference::ShortestDistance;
    bool predefined_order = true;
    double walking_speed_mps = 1.35;
    double default_visit_seconds = -1;  // negative keeps the catalog duration
    std::unordered_map<int, double> observed_travel_seconds;
    std::unordered_map<int, EdgeDelayObservation> observed_delays;
};

struct TouristAgentRecord {
    int agent_id = -1;
    Mode mode = Mode::Pedestrian;
    int attractions_total = 0;
    int attractions_visited = 0;
    double departure_seconds = -1;
    double completion_seconds = -1;
    double travel_seconds = 0;
    double waiting_seconds = 0;
    double visit_seconds = 0;
    bool generated = false;
    bool active = false;
    bool completed = false;
    bool failed = false;
    std::string incomplete_reason;
    // Planned route length and what was still left when the run ended (0 for a
    // completed itinerary), to separate a near-complete timeout from an early stop.
    double distance_total_m = 0;
    double distance_remaining_m = 0;
};

struct EdgeSnapshot {
    double time_seconds = 0;
    double interval_seconds = 0;
    int edge_id = -1;
    int from = -1;
    int to = -1;
    double length_m = 0;
    uint8_t allowed_modes = 0;
    int cars = 0;
    int bicycles = 0;
    int pedestrians = 0;
    double estimated_car_seconds = 0;
    double estimated_bicycle_seconds = 0;
    double estimated_pedestrian_seconds = 0;
    double car_density_per_km_lane = 0;
    double bicycle_density_per_km = 0;
    double pedestrian_density_per_km = 0;
    double mean_speed_mps = 0;
    double car_wait_seconds = 0;
    double bicycle_wait_seconds = 0;
    double pedestrian_wait_seconds = 0;
    double signal_delay_seconds = 0;
    bool closed = false;
    // Traversals completed during this interval and their mean delay beyond
    // free flow, per mode. These are the values congestion-aware routing uses.
    int car_traversals = 0;
    int bicycle_traversals = 0;
    int pedestrian_traversals = 0;
    double car_delay_seconds = 0;
    double bicycle_delay_seconds = 0;
    double pedestrian_delay_seconds = 0;
    // Instantaneous pedestrian crowding on the physical segment at snapshot time.
    double walkway_width_m = 0;
    double pedestrian_density_per_m2 = 0;
    double pedestrian_mean_speed_mps = 0;
    double pedestrian_speed_factor = 1;
};

struct IntersectionTransfer {
    int agent_id = -1;
    int node_id = -1;
    int incoming_edge = -1;
    int outgoing_edge = -1;
    Mode mode = Mode::Car;
    double time_seconds = 0;
};

// Limited global/local adapter: the city owns the agent state, while this
// controller is the single authority for an edge-to-edge intersection transfer.
class IntersectionTransferController {
public:
    void begin_step();
    bool try_transfer(const IntersectionTransfer& transfer, bool signal_allows_entry);
    const std::vector<IntersectionTransfer>& accepted() const { return accepted_; }

private:
    std::unordered_map<int, int> node_owner_;
    std::vector<IntersectionTransfer> accepted_;
};

struct BelgradeConfig {
    std::string scenario_name;
    int cars = 500;
    int bicycles = 100;
    int pedestrians = 500;
    int tourists = 0;
    int route_templates_per_mode = 48;
    int steps = 1200;
    double dt = 0.25;
    int csv_stride = 4;
    uint64_t seed = 42;
    std::string data_dir = "data/belgrade";
    std::string csv_path = "results/outputs/belgrade_full/trajectories.csv";
    std::string edge_metrics_path = "results/outputs/belgrade_full/edge_metrics.csv";
    std::string population_metrics_path = "results/outputs/belgrade_full/population_metrics.csv";
    std::string tourist_metrics_path = "results/outputs/belgrade_full/tourist_metrics.csv";
    std::string congestion_snapshots_path = "results/outputs/belgrade_full/congestion_snapshots.csv";
    std::string attractions_path;
    std::string replay_path;  // Optional tourist-only trace for the offline viewer.
    std::unordered_set<int> closed_edges;
    double center_lat = 0;
    double center_lon = 0;
    double center_radius_m = 0;
    PopulationMode population_mode = PopulationMode::Dynamic;
    double demand_multiplier = 1.0;
    std::array<double, 4> arrival_rates_per_minute{{0, 0, 0, 0}};
    std::array<SpeedDistribution, 4> speeds{{
        {13.0, 1.04, 7.0, 16.7}, {5.0, 0.4, 2.0, 8.0},
        {1.35, 0.108, 0.7, 2.0}, {1.15, 0.092, 0.6, 1.8}}};
    std::array<std::vector<int>, 4> spawn_nodes;
    std::array<std::vector<int>, 4> destination_nodes;
    SignalPlan signal_plan;
    TouristItineraryConfig tourist_itinerary;
    double congestion_snapshot_interval_s = 60;
    PedestrianFlowModel pedestrian_flow;
    NetworkLoadOptions network_options;  // used when run_belgrade loads data_dir itself
    // Background (non-tourist) random routes start and end only inside the
    // mode's largest strongly connected component, so templates do not fail
    // on small disconnected OSM islands. Configured spawn nodes are unaffected.
    bool background_routes_in_main_component = true;
    // Keep snapshots in BelgradeResult for tests and in-process analysis.
    // Long batch runs can switch this off to save memory; the CSV is unaffected.
    bool keep_snapshots_in_memory = true;
    // Fill BelgradeResult::observed_delays without writing or reading a CSV.
    bool collect_delays = false;
    bool profile_phases = false;
    bool reuse_step_storage = false;
    // Also aggregate pedestrian delays without tourist traversals in the same run.
    bool separate_tourist_delays = false;
};

struct BelgradeMetrics {
    int route_templates = 0;
    int completed_cars = 0;
    int completed_bicycles = 0;
    int completed_pedestrians = 0;
    int completed_tourists = 0;
    int red_violations = 0;
    int invalid_routes = 0;
    int vehicle_overlaps = 0;
    int red_stops = 0;
    int intersection_transfers = 0;
    double min_vehicle_gap = 1e30;
    double total_wait_seconds = 0;
    double tourist_travel_seconds = 0;
    double tourist_wait_seconds = 0;
    double tourist_leg_travel_seconds = 0;
    double signal_delay_seconds = 0;
    double pedestrian_crowd_slowdown_agent_seconds = 0;  // sum over steps of (1-f)*dt
    int tourist_legs_completed = 0;
    int tourist_attractions_visited = 0;
    int partial_tourists = 0;
    int failed_tourists = 0;
    int tourists_incomplete_at_end = 0;
    double load_seconds = 0;
    double route_seconds = 0;
    double simulation_seconds = 0;
    // Optional wall timers local to this scenario. Subphases overlap their parent.
    double initialization_seconds = 0, step_seconds = 0, delay_seconds = 0;
    double occupancy_seconds = 0, crowd_seconds = 0;
    AgentCounters cars;
    AgentCounters bicycles;
    AgentCounters pedestrians;
    AgentCounters tourists;
};

struct BelgradeResult {
    BelgradeMetrics metrics;
    int nodes = 0;
    int directed_edges = 0;
    int signals = 0;
    double simulated_seconds = 0;
    std::vector<EdgeObservation> edge_observations;
    std::vector<EdgeSnapshot> congestion_snapshots;
    // Car, bicycle, pedestrian. Same values as load_congestion_delays(), but
    // without the rounding of the CSV file. Filled when collect_delays is set.
    std::array<std::unordered_map<int, EdgeDelayObservation>, 3> observed_delays;
    std::unordered_map<int, EdgeDelayObservation> background_walking_delays;
    std::vector<TouristAgentRecord> tourist_records;
    bool safe() const { return metrics.red_violations == 0 && metrics.vehicle_overlaps == 0; }
};

struct SignalState {
    bool north_south = false;
    bool east_west = false;
    bool pedestrians = false;
};

SignalState signal_state_at(double seconds, int node_id = 0);
SignalState signal_state_at(double seconds, int node_id, const SignalPlan& plan);
// Loads config.data_dir and runs one simulation.
BelgradeResult run_belgrade(const BelgradeConfig& config, std::ostream* log = nullptr);
// Runs on an already loaded read-only network, avoiding repeated map loading.
BelgradeResult run_belgrade(const BelgradeNetwork& network, const BelgradeConfig& config,
                            std::ostream* log = nullptr);

// Provenance written next to every congestion_snapshots.csv as "<csv>.meta".
// Used to keep training (cost-producing) and evaluation runs separate.
struct CongestionProvenance {
    bool found = false;
    std::string scenario;
    uint64_t seed = 0;
    double duration_s = 0;
    double dt = 0;
    double demand_multiplier = 0;
    std::string format_version;
};
CongestionProvenance read_congestion_provenance(const std::string& snapshots_path);

// Reads a congestion_snapshots.csv written by run_belgrade and aggregates the
// per-interval delay of one mode into per-edge observations (traversal-weighted
// mean). Rows with time_s outside [from_s, to_s] are ignored. Empty output paths
// in BelgradeConfig disable the corresponding CSV file.
std::unordered_map<int, EdgeDelayObservation> load_congestion_delays(
    const std::string& path, Mode mode, double from_s = -1.0e30, double to_s = 1.0e30);

}  // namespace bg
