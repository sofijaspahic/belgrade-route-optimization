// city.hpp — tourists walking through Belgrade's street network.
//
// Two layers work together every time step:
//   * strategic (this file): every agent follows a route over the OSM street graph
//     (next node to walk to), visits attractions, then goes back to where it came from;
//   * operational (crowd.hpp): our ORCA engine turns "walk towards the next node" into
//     collision-free motion among all other pedestrians.
// Routing is either "shortest" (distance) or "crowd_aware" (edge travel times are updated
// from the measured pedestrian density, so agents avoid congested streets).
#pragma once

#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "crowd.hpp"
#include "yaml.hpp"

namespace cm {

// ---------------------------------------------------------------- street graph
struct Edge {
    int u = 0, v = 0;
    double length = 0, width = 3;
    std::string highway, name;
};

class StreetGraph {
public:
    void load(const std::string& processed_dir, const Projection& proj);
    int size() const { return static_cast<int>(pos_.size()); }
    const Vec2& node(int i) const { return pos_[i]; }
    const std::vector<Edge>& edges() const { return edges_; }
    int nearest_node(const Vec2& p) const;
    // CSR adjacency: neighbors of node i are adj_[start_[i] .. start_[i+1]) as (node, edge)
    const std::vector<int>& adj_start() const { return start_; }
    const std::vector<std::pair<int, int>>& adj() const { return adj_; }
    Vec2 min_corner() const { return lo_; }
    Vec2 max_corner() const { return hi_; }

private:
    std::vector<Vec2> pos_;
    std::vector<Edge> edges_;
    std::vector<int> start_;
    std::vector<std::pair<int, int>> adj_;
    Vec2 lo_, hi_;
};

// Shortest-path trees towards a set of target nodes: next_node(t, n) is the node to walk to
// from n in order to reach target t. One Dijkstra per target; targets are independent, so
// they are computed in parallel (OpenMP).
class Router {
public:
    void compute(const StreetGraph& g, const std::vector<double>& edge_cost, const std::vector<int>& targets);
    int next_node(int t, int n) const { return next_[static_cast<size_t>(t) * n_ + n]; }
    int next_edge(int t, int n) const { return next_edge_[static_cast<size_t>(t) * n_ + n]; }
    double cost(int t, int n) const { return cost_[static_cast<size_t>(t) * n_ + n]; }
    size_t memory_bytes() const { return next_.size() * 8 + cost_.size() * 4; }
    int target_node(int t) const { return targets_[t]; }
    double last_ms() const { return last_ms_; }

private:
    size_t n_ = 0;
    std::vector<int> targets_, next_, next_edge_;
    std::vector<float> cost_;   // float: the tables are (targets x nodes), memory matters for the whole city
    double last_ms_ = 0;
};

// ---------------------------------------------------------------- attractions and entries
struct Poi {
    std::string id, name;
    Vec2 p;
    int node = -1;
    double visit_min = 30, capacity = 500, popularity = 0.5;
    int inside = 0;          // agents currently visiting
    int visits = 0;          // total visits so far
    double peak_ratio = 0;   // max inside / capacity
};

struct Entry {               // where agents appear and leave: transit stops, hotels
    std::string name;
    Vec2 p;
    int node = -1;
    double weight = 1;
};

// ---------------------------------------------------------------- agents
enum class Kind : uint8_t { Tourist, Local };
enum class State : uint8_t { Walking, Visiting, Done };

struct Agent {
    int id = 0;                  // index in CrowdSim
    Kind kind = Kind::Tourist;
    State state = State::Walking;
    std::vector<int> plan;       // router targets to reach, in order (POIs ..., then exit entry)
    size_t plan_pos = 0;
    int cur_node = -1, next_node = -1, cur_edge = -1;
    double pref_speed = 1.2;
    double t_spawn = 0, t_done = -1, visit_end = 0;
    double walk_s = 0, dist_m = 0, freeflow_s = 0, shortest_m = 0;
    // time lost to crowding: walking time minus the time the walked distance would take at
    // the preferred speed (>= 0 up to numerical noise); detour = walked - shortest distance
    double crowd_delay_s() const { return walk_s - dist_m / pref_speed; }
    double detour_m() const { return dist_m - shortest_m; }
};

struct Snapshot {                // one row of the time series (every `metrics_every_s`)
    double t = 0;
    int walking = 0, visiting = 0, done = 0;
    double mean_speed = 0, speed_ratio = 0, max_density = 0, mean_density = 0;
    std::string busiest_street;
    double step_ms = 0, route_ms = 0;
};

struct Summary {
    int spawned = 0, finished = 0;
    double mean_delay_s = 0, p95_delay_s = 0, mean_detour_m = 0, mean_trip_min = 0, mean_speed_ratio = 0;
    double max_density = 0, mean_step_ms = 0;
    std::string busiest_street;
};

class CitySim {
public:
    CitySim(const YamlNode& cfg, const std::string& root_dir);

    void step();
    bool done() const { return t_ >= t_end_; }
    double time() const { return t_; }          // seconds since simulation start
    double clock_s() const { return t0_clock_ + t_; }   // seconds since midnight
    double duration() const { return t_end_; }          // simulated seconds in total
    const Router& router() const { return router_; }    // current routes (the viewer draws them)

    const StreetGraph& graph() const { return graph_; }
    const CrowdSim& crowd() const { return crowd_; }
    const std::vector<Poi>& pois() const { return pois_; }
    const std::vector<Entry>& entries() const { return entries_; }
    const std::vector<Agent>& agents() const { return agents_; }
    const std::vector<double>& edge_density() const { return density_; }
    const std::vector<Snapshot>& series() const { return series_; }
    const std::string& routing() const { return routing_; }
    bool pedestrian_green() const;

    Summary summary() const;
    void write_outputs(const std::string& dir) const;

private:
    void spawn(double dt);
    void spawn_agent(Kind kind);
    void start_leg(Agent& a);
    void update_agent(Agent& a);
    void update_density();
    void reroute();
    void record_snapshot();

    // configuration
    Projection proj_;
    CrowdParams cp_;
    std::string routing_;
    double t_ = 0, t_end_ = 7200, t0_clock_ = 10 * 3600;
    double tourist_rate_ = 20, local_rate_ = 30;   // agents per minute
    int wish_min_ = 2, wish_max_ = 4;
    double tourist_speed_ = 1.1, local_speed_ = 1.35, speed_sd_ = 0.2, radius_ = 0.25;
    double visit_stretch_ = 0.35, arrive_radius_ = 2.0;
    double reroute_every_s_ = 60, metrics_every_s_ = 60, next_reroute_ = 0, next_metrics_ = 0;
    double density_every_s_ = 10, next_density_ = 0;   // street densities are measured this often
    double free_speed_ = 1.3, min_rel_speed_ = 0.1, density_smoothing_ = 0.5;
    double crowd_penalty_ = 0;   // extra "discomfort" cost per (person/m2): makes routes avoid crowds earlier
    double max_trip_m_ = 4000;                          // tourists pick attractions within this walk
    bool intersection_control_ = false;
    Vec2 intersection_center_;
    double intersection_hold_radius_ = 18.0;
    double intersection_clear_radius_ = 5.0;
    std::vector<double> traj_times_;
    double traj_every_s_ = 0;

    // state
    StreetGraph graph_;
    CrowdSim crowd_;
    std::vector<Poi> pois_;
    std::vector<Entry> entries_;
    std::vector<Agent> agents_;
    std::vector<int> crowd_to_agent_;
    std::vector<double> length_cost_, edge_cost_, density_;
    std::vector<int> edge_count_;
    Router len_router_, router_;
    std::mt19937_64 rng_;
    std::vector<Snapshot> series_;
    double step_ms_sum_ = 0;
    long steps_ = 0;
    std::string traj_path_;
};

// Weidmann (1993) relative walking speed v(rho)/v0 for pedestrians.
double weidmann_rel_speed(double rho);
bool intersection_pedestrian_green(double time_s);

}  // namespace cm
