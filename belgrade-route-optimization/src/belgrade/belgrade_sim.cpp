#include "belgrade_sim.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>
#include <queue>
#include <random>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <utility>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace bg {

using Clock = std::chrono::steady_clock;
constexpr uint8_t CAR = 1, BIKE = 2, FOOT = 4;

uint8_t mode_bit(Mode mode) { return static_cast<uint8_t>(mode); }

// Number to text without iostream. The MinGW standard library calls the
// process-wide setlocale() for every floating-point value written with <<, so
// threads that write their own files still wait for each other.
class CsvRow {
public:
    void clear() { text_.clear(); }
    // Same text as an ostream with the default format (six significant digits).
    CsvRow& add(double value) {
        char buffer[32];
        const auto end = std::to_chars(buffer, buffer + sizeof buffer, value,
                                       std::chars_format::general, 6).ptr;
        return append(buffer, end);
    }
    CsvRow& add(int value) {
        char buffer[16];
        return append(buffer, std::to_chars(buffer, buffer + sizeof buffer, value).ptr);
    }
    void write_line(std::ostream& out) {
        text_.back() = '\n';
        out.write(text_.data(), static_cast<std::streamsize>(text_.size()));
    }

private:
    CsvRow& append(const char* begin, const char* end) {
        text_.append(begin, end);
        text_ += ',';
        return *this;
    }
    std::string text_;
};

std::vector<std::string> split_csv(const std::string& line) {
    std::vector<std::string> result;
    std::stringstream stream(line);
    std::string cell;
    while (std::getline(stream, cell, ',')) result.push_back(cell);
    if (!line.empty() && line.back() == ',') result.emplace_back();
    return result;
}

struct RawEdge {
    int from = -1, to = -1;
    NetworkEdge edge;
};

int BelgradeNetwork::mode_index(Mode mode) {
    return mode == Mode::Car ? 0 : mode == Mode::Bicycle ? 1 : 2;
}

const NetworkNode& BelgradeNetwork::node(int id) const {
    if (id < 0 || id >= node_count()) throw std::out_of_range("network node id");
    return nodes_[static_cast<size_t>(id)];
}

const NetworkEdge& BelgradeNetwork::edge(int id) const {
    if (id < 0 || id >= edge_count()) throw std::out_of_range("network edge id");
    return edges_[static_cast<size_t>(id)];
}

const std::vector<int>& BelgradeNetwork::candidates(Mode mode) const {
    return candidates_[mode_index(mode)];
}

double BelgradeNetwork::heuristic(int a, int b) const {
    return cm::norm(nodes_[static_cast<size_t>(a)].position - nodes_[static_cast<size_t>(b)].position);
}

void BelgradeNetwork::load(const std::string& directory, const NetworkLoadOptions& options) {
        nodes_.clear(); edges_.clear(); start_.clear(); contraflow_start_.clear(); signals_ = 0;
        highway_classes_.clear(); primary_edges_ = 0; segments_ = 0;
        for (auto& list : candidates_) list.clear();
        for (auto& list : main_component_) list.clear();
        for (int& size : main_component_size_) size = 0;
        std::ifstream nf(directory + "/nodes.csv");
        if (!nf) throw std::runtime_error("cannot open " + directory + "/nodes.csv");
        std::string line;
        std::getline(nf, line);
        cm::Projection projection;
        while (std::getline(nf, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto c = split_csv(line);
            if (c.size() < 6) continue;
            const int id = std::stoi(c[0]);
            if (id >= static_cast<int>(nodes_.size())) nodes_.resize(static_cast<size_t>(id) + 1);
            nodes_[id] = {projection.to_xy(std::stod(c[2]), std::stod(c[3])), c[4] == "1", c[5] == "1"};
            signals_ += nodes_[id].signal;
        }

        std::ifstream rf(directory + "/roads.csv");
        if (!rf) throw std::runtime_error("cannot open " + directory + "/roads.csv");
        std::getline(rf, line);
        std::vector<RawEdge> raw;
        std::vector<RawEdge> contraflow;
        raw.reserve(1'400'000);
        std::unordered_map<std::string, uint16_t> highway_index;
        // A oneway tag on these ways is meant for people on foot as well.
        auto pedestrian_way = [](const std::string& highway) {
            return highway == "footway" || highway == "path" || highway == "steps" ||
                   highway == "corridor";
        };
        while (std::getline(rf, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto c = split_csv(line);
            if (c.size() < 10) continue;
            int u = std::stoi(c[2]), v = std::stoi(c[3]);
            NetworkEdge edge;
            edge.source_segment_id = std::stoi(c[0]);
            edge.segment = segments_++;
            edge.length_m = std::stof(c[4]);
            edge.lanes = std::clamp(std::stoi(c[5]), 1, 12);
            edge.speed_mps = std::stof(c[6]);
            int oneway = std::stoi(c[7]);
            edge.allowed_modes = static_cast<uint8_t>(std::stoi(c[8]));
            const std::string& highway = c[9];
            auto [class_it, new_class] = highway_index.emplace(
                highway, static_cast<uint16_t>(highway_classes_.size()));
            if (new_class) highway_classes_.push_back(highway);
            edge.highway = class_it->second;
            if (oneway >= 0) { edge.from = u; edge.to = v; raw.push_back({u, v, edge}); }
            if (oneway <= 0) { edge.from = v; edge.to = u; raw.push_back({v, u, edge}); }
            if (oneway != 0 && options.pedestrians_ignore_oneway && (edge.allowed_modes & FOOT) &&
                !pedestrian_way(highway)) {
                NetworkEdge reverse = edge;
                reverse.from = oneway > 0 ? v : u;
                reverse.to = oneway > 0 ? u : v;
                reverse.allowed_modes = FOOT;
                reverse.lanes = 1;
                reverse.pedestrian_contraflow = true;
                contraflow.push_back({reverse.from, reverse.to, reverse});
            }
        }
        if (highway_classes_.empty()) highway_classes_.push_back("");

        start_.assign(nodes_.size() + 1, 0);
        for (const auto& edge : raw) ++start_[static_cast<size_t>(edge.from) + 1];
        for (size_t i = 0; i < nodes_.size(); ++i) start_[i + 1] += start_[i];
        edges_.resize(raw.size());
        std::vector<int> fill(start_.begin(), start_.end() - 1);
        for (const auto& item : raw) {
            int index = fill[item.from]++;
            edges_[index] = item.edge;
            edges_[index].id = index;
        }
        primary_edges_ = static_cast<int>(edges_.size());
        if (!contraflow.empty()) {
            // Canonical edge of each one-way segment, so closing that street
            // also closes the walking direction against the traffic.
            std::vector<int> canonical(static_cast<size_t>(segments_), -1);
            for (const auto& edge : edges_)
                if (canonical[static_cast<size_t>(edge.segment)] < 0)
                    canonical[static_cast<size_t>(edge.segment)] = edge.id;
            contraflow_start_.assign(nodes_.size() + 1, 0);
            for (const auto& item : contraflow) ++contraflow_start_[static_cast<size_t>(item.from) + 1];
            for (size_t i = 0; i < nodes_.size(); ++i) contraflow_start_[i + 1] += contraflow_start_[i];
            edges_.resize(static_cast<size_t>(primary_edges_) + contraflow.size());
            std::vector<int> contraflow_fill(contraflow_start_.begin(), contraflow_start_.end() - 1);
            for (const auto& item : contraflow) {
                const int index = primary_edges_ + contraflow_fill[static_cast<size_t>(item.from)]++;
                edges_[static_cast<size_t>(index)] = item.edge;
                edges_[static_cast<size_t>(index)].id = index;
                edges_[static_cast<size_t>(index)].twin = canonical[static_cast<size_t>(item.edge.segment)];
            }
        }
        for (int mode : {CAR, BIKE, FOOT}) {
            const Mode typed_mode = mode == CAR ? Mode::Car : mode == BIKE ? Mode::Bicycle : Mode::Pedestrian;
            auto& candidates = candidates_[mode_index(typed_mode)];
            std::vector<uint8_t> accessible(nodes_.size(), 0);
            for (const auto& edge : edges_) if (edge.allowed_modes & mode) {
                accessible[static_cast<size_t>(edge.from)] = 1;
                accessible[static_cast<size_t>(edge.to)] = 1;
            }
            for (int node = 0; node < static_cast<int>(nodes_.size()); ++node)
                if (accessible[static_cast<size_t>(node)]) candidates.push_back(node);
        }
        compute_main_components();
}

// Largest strongly connected component per mode (iterative Kosaraju). On a
// real city graph it holds the vast majority of nodes; on tiny hand-made test
// graphs (DAGs) every component is small, and then no restriction is applied.
void BelgradeNetwork::compute_main_components() {
    const int n = node_count();
    for (int mode : {CAR, BIKE, FOOT}) {
        const Mode typed_mode = mode == CAR ? Mode::Car : mode == BIKE ? Mode::Bicycle : Mode::Pedestrian;
        const int slot = mode_index(typed_mode);
        main_component_[slot].clear();
        main_component_size_[slot] = 0;
        const auto& nodes = candidates_[slot];
        if (nodes.empty()) continue;
        // Reverse adjacency (CSR) restricted to this mode.
        std::vector<int> reverse_start(static_cast<size_t>(n) + 1, 0);
        for (const auto& edge : edges_)
            if (edge.allowed_modes & mode) ++reverse_start[static_cast<size_t>(edge.to) + 1];
        for (int i = 0; i < n; ++i) reverse_start[i + 1] += reverse_start[i];
        std::vector<int> reverse_items(static_cast<size_t>(reverse_start[n]));
        {
            std::vector<int> fill(reverse_start.begin(), reverse_start.end() - 1);
            for (const auto& edge : edges_)
                if (edge.allowed_modes & mode) reverse_items[static_cast<size_t>(fill[edge.to]++)] = edge.from;
        }
        // Pass 1: finishing order on the forward graph.
        std::vector<uint8_t> visited(static_cast<size_t>(n), 0);
        std::vector<int> order;
        order.reserve(nodes.size());
        std::vector<int> stack_node, stack_next;
        for (int root : nodes) {
            if (visited[static_cast<size_t>(root)]) continue;
            visited[static_cast<size_t>(root)] = 1;
            stack_node.assign(1, root);
            stack_next.assign(1, 0);
            while (!stack_node.empty()) {
                const int u = stack_node.back();
                int& next = stack_next.back();
                // Forward neighbours of u are enumerated lazily by position.
                int pushed = -1;
                const int primary_count = start_[u + 1] - start_[u];
                const int contra_count = contraflow_start_.empty() ? 0
                    : contraflow_start_[u + 1] - contraflow_start_[u];
                while (next < primary_count + contra_count) {
                    const NetworkEdge& edge = next < primary_count
                        ? edges_[static_cast<size_t>(start_[u] + next)]
                        : edges_[static_cast<size_t>(primary_edges_ + contraflow_start_[u] + next - primary_count)];
                    ++next;
                    if (!(edge.allowed_modes & mode) || visited[static_cast<size_t>(edge.to)]) continue;
                    pushed = edge.to;
                    break;
                }
                if (pushed >= 0) {
                    visited[static_cast<size_t>(pushed)] = 1;
                    stack_node.push_back(pushed);
                    stack_next.push_back(0);
                } else {
                    order.push_back(u);
                    stack_node.pop_back();
                    stack_next.pop_back();
                }
            }
        }
        // Pass 2: components on the reverse graph in reverse finishing order.
        std::vector<int> component(static_cast<size_t>(n), -1);
        std::vector<int> sizes;
        std::vector<int> stack;
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            if (component[static_cast<size_t>(*it)] >= 0) continue;
            const int id = static_cast<int>(sizes.size());
            sizes.push_back(0);
            stack.assign(1, *it);
            component[static_cast<size_t>(*it)] = id;
            while (!stack.empty()) {
                const int u = stack.back();
                stack.pop_back();
                ++sizes.back();
                for (int k = reverse_start[u]; k < reverse_start[u + 1]; ++k) {
                    const int w = reverse_items[static_cast<size_t>(k)];
                    if (component[static_cast<size_t>(w)] >= 0) continue;
                    component[static_cast<size_t>(w)] = id;
                    stack.push_back(w);
                }
            }
        }
        const auto largest = std::max_element(sizes.begin(), sizes.end());
        if (largest == sizes.end()) continue;
        main_component_size_[slot] = *largest;
        // Only restrict when the main component is clearly the network itself.
        if (*largest * 2 < static_cast<int>(nodes.size())) continue;
        const int main_id = static_cast<int>(largest - sizes.begin());
        main_component_[slot].assign(static_cast<size_t>(n), 0);
        for (int node : nodes)
            if (component[static_cast<size_t>(node)] == main_id) main_component_[slot][static_cast<size_t>(node)] = 1;
    }
}

bool BelgradeNetwork::in_main_component(int node_id, Mode mode) const {
    if (node_id < 0 || node_id >= node_count()) return false;
    const auto& mask = main_component_[mode_index(mode)];
    if (mask.empty()) {
        const auto& list = candidates(mode);
        return std::binary_search(list.begin(), list.end(), node_id);
    }
    return mask[static_cast<size_t>(node_id)] != 0;
}

RoutePlan BelgradeNetwork::request_route(const RouteRequest& request) const {
    return request_route(request, request.source_node, request.target_node);
}

RoutePlan BelgradeNetwork::request_route(const RouteRequest& request, int source, int target) const {
        RoutePlan plan;
        if (source < 0 || source >= node_count() || target < 0 || target >= node_count() || source == target)
            return plan;
        if (request.mode == Mode::Pedestrian &&
            !(std::isfinite(request.walking_speed_mps) && request.walking_speed_mps >= 0.1))
            throw std::invalid_argument("invalid walking speed");
        const uint8_t mode = mode_bit(request.mode);
        const int n = node_count();
        // Search arrays are kept per thread and only the touched nodes are reset.
        // Allocating them for each query costs more than 5 MB of fresh pages on
        // the full map, and all threads compete for the page tables.
        struct Search {
            std::vector<float> distance;
            std::vector<int> previous, touched;
        };
        static thread_local Search search;
        for (int node : search.touched) {
            search.distance[static_cast<size_t>(node)] = std::numeric_limits<float>::infinity();
            search.previous[static_cast<size_t>(node)] = -1;
        }
        search.touched.clear();
        if (search.distance.size() < static_cast<size_t>(n)) {
            search.distance.resize(static_cast<size_t>(n), std::numeric_limits<float>::infinity());
            search.previous.resize(static_cast<size_t>(n), -1);
        }
        auto& distance = search.distance;
        auto& previous = search.previous;
        using Item = std::pair<float, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
        const double mode_speed = request.mode == Mode::Car ? 50.0 :
                                  request.mode == Mode::Bicycle ? 8.0 : std::max(2.0, request.walking_speed_mps);
        auto free_flow = [&](const NetworkEdge& edge) {
            const double speed = request.mode == Mode::Car ? edge.speed_mps :
                                 request.mode == Mode::Bicycle ? std::min(edge.speed_mps, 5.0) : request.walking_speed_mps;
            return edge.length_m / std::max(0.1, speed);
        };
        auto cost = [&](const NetworkEdge& edge) {
            if (request.preference == RoutePreference::ShortestDistance) return edge.length_m;
            const double base = free_flow(edge);
            if (request.preference == RoutePreference::CongestionAwareTime) {
                double congested = base;
                auto delay = request.observed_delays.find(edge.id);
                if (delay != request.observed_delays.end() && delay->second.samples > 0) {
                    const double n = delay->second.samples;
                    const double weight = n / (n + std::max(0.0, request.delay_prior_samples));
                    congested = base + weight * std::max(0.0, delay->second.mean_delay_seconds);
                }
                auto observed = request.observed_travel_seconds.find(edge.id);
                if (observed != request.observed_travel_seconds.end())
                    congested = std::max(congested, observed->second);
                return congested;
            }
            return base;
        };
        auto estimate_remaining = [&](int node) {
            return request.preference == RoutePreference::ShortestDistance
                ? heuristic(node, target) : heuristic(node, target) / mode_speed;
        };
        search.touched.push_back(source);
        distance[source] = 0;
        queue.push({static_cast<float>(estimate_remaining(source)), source});
        int expanded = 0;
        while (!queue.empty() && expanded < 800'000) {
            auto [estimate, u] = queue.top();
            queue.pop();
            if (estimate > distance[u] + estimate_remaining(u) + 0.01f) continue;
            if (u == target) break;
            ++expanded;
            for_each_out_edge(u, [&](const NetworkEdge& edge) {
                if (!(edge.allowed_modes & mode) || request.closed_edges.count(edge.id) ||
                    (edge.twin >= 0 && request.closed_edges.count(edge.twin))) return;
                float next = distance[u] + static_cast<float>(cost(edge));
                if (next >= distance[edge.to]) return;
                if (previous[edge.to] < 0) search.touched.push_back(edge.to);
                distance[edge.to] = next;
                previous[edge.to] = edge.id;
                queue.push({next + static_cast<float>(estimate_remaining(edge.to)), edge.to});
            });
        }
        if (previous[target] < 0) return plan;
        for (int node = target; node != source;) {
            int edge = previous[node];
            if (edge < 0) return {};
            plan.edge_ids.push_back(edge);
            node = edges_[static_cast<size_t>(edge)].from;
        }
        std::reverse(plan.edge_ids.begin(), plan.edge_ids.end());
        for (int edge_id : plan.edge_ids) {
            const auto& item = edges_[static_cast<size_t>(edge_id)];
            plan.length_m += item.length_m;
            plan.free_flow_seconds += free_flow(item);
            // The search objective may be metres, but this public field is
            // always a time in seconds.
            plan.estimated_travel_seconds += request.preference == RoutePreference::ShortestDistance
                ? free_flow(item) : cost(item);
        }
        return plan;
}

int BelgradeNetwork::nearest_node(const cm::Vec2& position, Mode mode, double maximum_distance_m,
                                  bool main_component_only) const {
    int best = -1;
    double best_sq = maximum_distance_m * maximum_distance_m;
    const auto& mask = main_component_[mode_index(mode)];
    const bool restrict = main_component_only && !mask.empty();
    for (int node_id : candidates(mode)) {
        if (restrict && !mask[static_cast<size_t>(node_id)]) continue;
        const double d2 = cm::abs_sq(nodes_[static_cast<size_t>(node_id)].position - position);
        if (d2 < best_sq) { best_sq = d2; best = node_id; }
    }
    return best;
}

double weidmann_speed_factor(double density_per_m2, double gamma, double jam_density, double minimum_factor) {
    const double floor = std::clamp(minimum_factor, 0.0, 1.0);
    if (!(density_per_m2 > 0) || !(jam_density > 0)) return 1.0;
    if (density_per_m2 >= jam_density) return floor;
    const double factor = 1.0 - std::exp(-gamma * (1.0 / density_per_m2 - 1.0 / jam_density));
    return std::clamp(std::max(factor, floor), 0.0, 1.0);
}

std::unordered_map<std::string, double> default_walkway_widths() {
    // Effective walkable width in metres. Streets count both sidewalks.
    // Modelling assumptions for Belgrade, to be refined with measurements.
    return {
        {"footway", 2.0}, {"path", 1.5}, {"steps", 2.0}, {"corridor", 2.0},
        {"pedestrian", 8.0}, {"living_street", 4.0}, {"track", 2.5},
        {"cycleway", 1.5}, {"service", 2.0}, {"residential", 3.0},
        {"unclassified", 3.0}, {"tertiary", 4.0}, {"secondary", 5.0},
        {"primary", 6.0}, {"trunk", 3.0}, {"primary_link", 2.0},
        {"secondary_link", 2.0}, {"tertiary_link", 2.0}, {"trunk_link", 2.0},
    };
}

double walkway_width_m(const std::string& highway_class, const PedestrianFlowModel& model) {
    auto custom = model.width_by_highway.find(highway_class);
    if (custom != model.width_by_highway.end() && custom->second > 0) return custom->second;
    static const auto defaults = default_walkway_widths();
    auto standard = defaults.find(highway_class);
    if (standard != defaults.end()) return standard->second;
    return std::max(0.1, model.default_width_m);
}

bool TouristItinerary::visit(int node_id) {
    if (complete() || attraction_nodes[next_visit] != node_id) return false;
    ++next_visit;
    return true;
}

void IntersectionTransferController::begin_step() {
    node_owner_.clear();
    accepted_.clear();
}

bool IntersectionTransferController::try_transfer(const IntersectionTransfer& transfer,
                                                  bool signal_allows_entry) {
    if (!signal_allows_entry || transfer.node_id < 0 || node_owner_.count(transfer.node_id)) return false;
    node_owner_[transfer.node_id] = transfer.agent_id;
    accepted_.push_back(transfer);
    return true;
}

namespace {

// Portable random variates. The <random> distributions are implementation-
// defined (MSVC and libstdc++ turn the same engine output into different
// numbers), so one seed used to describe a different scenario on a Windows
// laptop and on a Linux cluster. std::mt19937_64 itself is fully specified.
double portable_uniform01(std::mt19937_64& engine) {
    return static_cast<double>(engine() >> 11) * (1.0 / 9007199254740992.0);  // [0, 1)
}
size_t portable_index(std::mt19937_64& engine, size_t count) {  // unbiased, count >= 1
    const uint64_t range = static_cast<uint64_t>(count);
    const uint64_t limit = std::numeric_limits<uint64_t>::max() -
                           std::numeric_limits<uint64_t>::max() % range;
    uint64_t value = engine();
    while (value >= limit) value = engine();
    return static_cast<size_t>(value % range);
}
double portable_normal(std::mt19937_64& engine, double mean, double standard_deviation) {
    const double u1 = 1.0 - portable_uniform01(engine);  // (0, 1]
    const double u2 = portable_uniform01(engine);
    return mean + standard_deviation * std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2);
}
double portable_exponential(std::mt19937_64& engine, double rate) {
    return -std::log(1.0 - portable_uniform01(engine)) / rate;
}

struct RouteTemplate {
    struct Stop { int after_edge = -1; double visit_seconds = 0; };
    Mode mode = Mode::Car;
    std::vector<int> edges;
    std::vector<Stop> stops;
    bool tourist = false;
    int attraction_count = 0;
};

struct MobileAgent {
    int id = 0;
    Mode mode = Mode::Car;
    int route = -1;
    int route_pos = 0;
    int lane = 0;
    float progress = 0;
    float speed = 0;
    float desired_speed = 0;
    float radius = 1;
    double depart = 0;
    double edge_enter_time = 0;
    double edge_wait_seconds = 0;
    double total_wait_seconds = 0;
    bool active = false;
    bool generated = false;
    bool done = false;
    bool red_waiting = false;
    bool tourist = false;
    size_t next_stop = 0;
    double visit_until = -1;
    double leg_start_time = -1;
    double visit_seconds = 0;
    double completion_time = -1;
    int attractions_visited = 0;
    bool stop_edge_finished = false;
    int crowd_id = -1;
};

struct EdgeAccumulator {
    // Lazily reset counters only on an edge's first visit in a new step.
    int last_step = -1, present = 0, queued = 0;
    int traversals[3] = {0, 0, 0};
    int maximum_occupancy = 0;
    int maximum_queue = 0;
    double traversal_seconds = 0;
    double wait_seconds = 0;
    double observed_wait_seconds[3] = {0, 0, 0};
    double signal_delay_seconds = 0;
    // Since the previous congestion snapshot (reset after every snapshot).
    int interval_traversals[3] = {0, 0, 0};
    double interval_delay_seconds[3] = {0, 0, 0};
    int background_walks = 0;
    double background_delay = 0;
    double interval_wait_seconds[3] = {0, 0, 0};
    double interval_signal_delay_seconds = 0;

    void reset_interval() {
        background_walks = 0;
        background_delay = 0;
        for (int m = 0; m < 3; ++m) {
            interval_traversals[m] = 0;
            interval_delay_seconds[m] = 0;
            interval_wait_seconds[m] = 0;
        }
        interval_signal_delay_seconds = 0;
    }
};

int mode_slot(Mode mode) {
    return mode == Mode::Car ? 0 : mode == Mode::Bicycle ? 1 : 2;
}

AgentCounters& counters_for(BelgradeMetrics& metrics, const MobileAgent& agent) {
    if (agent.tourist) return metrics.tourists;
    if (agent.mode == Mode::Car) return metrics.cars;
    if (agent.mode == Mode::Bicycle) return metrics.bicycles;
    return metrics.pedestrians;
}

uint64_t lane_key(int edge, int lane) {
    return (static_cast<uint64_t>(static_cast<uint32_t>(edge)) << 8U) |
           static_cast<uint64_t>(static_cast<uint8_t>(lane));
}

const char* mode_name(Mode mode) {
    if (mode == Mode::Car) return "car";
    if (mode == Mode::Bicycle) return "bicycle";
    return "pedestrian";
}

bool movement_green(const BelgradeNetwork& network, int edge_id, double time, Mode mode,
                    const SignalPlan& plan) {
    const NetworkEdge& edge = network.edge(edge_id);
    int target = edge.to;
    if (!network.node(target).signal) return true;
    SignalState signal = signal_state_at(time, target, plan);
    if (mode == Mode::Pedestrian) return signal.pedestrians;
    cm::Vec2 direction = network.node(target).position - network.node(edge.from).position;
    bool north_south = std::fabs(direction.y) >= std::fabs(direction.x);
    return north_south ? signal.north_south : signal.east_west;
}

cm::Vec2 edge_position(const BelgradeNetwork& network, int edge_id, float progress) {
    const NetworkEdge& edge = network.edge(edge_id);
    cm::Vec2 a = network.node(edge.from).position;
    cm::Vec2 b = network.node(edge.to).position;
    double t = edge.length_m > 0 ? std::clamp(static_cast<double>(progress / edge.length_m), 0.0, 1.0) : 0;
    return a + (b - a) * t;
}

std::vector<RouteTemplate> make_templates(const BelgradeNetwork& network, Mode mode, int count, uint64_t seed,
                                          const std::unordered_set<int>& closed_edges,
                                          const cm::Vec2* center, double center_radius_m,
                                          const std::vector<int>& configured_sources,
                                          const std::vector<int>& configured_destinations, int& invalid,
                                          bool main_component_only) {
    std::vector<RouteTemplate> routes(static_cast<size_t>(count));
    std::vector<int> candidates;
    candidates.reserve(network.candidates(mode).size());
    for (int node_id : network.candidates(mode)) {
        if (main_component_only && !network.in_main_component(node_id, mode)) continue;
        if (!center || cm::norm(network.node(node_id).position - *center) <= center_radius_m)
            candidates.push_back(node_id);
    }
    auto valid_for_mode = [&](int node_id) {
        return node_id >= 0 && node_id < network.node_count() &&
               std::binary_search(network.candidates(mode).begin(), network.candidates(mode).end(), node_id) &&
               (!center || cm::norm(network.node(node_id).position - *center) <= center_radius_m);
    };
    std::vector<int> sources = configured_sources.empty() ? candidates : configured_sources;
    std::vector<int> destinations = configured_destinations.empty() ? candidates : configured_destinations;
    sources.erase(std::remove_if(sources.begin(), sources.end(),
                                 [&](int id) { return !valid_for_mode(id); }), sources.end());
    destinations.erase(std::remove_if(destinations.begin(), destinations.end(),
                                      [&](int id) { return id < 0 || id >= network.node_count(); }),
                       destinations.end());
    if (sources.empty() || destinations.empty())
        throw std::runtime_error("no valid configured spawn or destination nodes for a transport mode");
#pragma omp parallel for schedule(dynamic)
    for (int index = 0; index < count; ++index) {
        std::mt19937_64 rng(seed + static_cast<uint64_t>(index) * 7919 + mode_bit(mode) * 104729);
        RouteTemplate best;
        best.mode = mode;
        const double minimum = mode == Mode::Pedestrian ? 200.0 : mode == Mode::Bicycle ? 500.0 : 800.0;
        const double maximum = mode == Mode::Pedestrian ? 1'500.0 : mode == Mode::Bicycle ? 4'000.0 : 6'000.0;
        for (int attempt = 0; attempt < 20 && best.edges.empty(); ++attempt) {
            // Draw pairs until the straight-line distance fits the trip-length
            // band (cheap), then try to route (expensive). Previously each of
            // the 20 attempts drew a single pair, so on the whole-city graph a
            // mode could end up with no template purely by bad luck of the seed.
            int source = -1, target = -1;
            for (int draw = 0; draw < 2000; ++draw) {
                const int a = sources[portable_index(rng, sources.size())];
                const int b = destinations[portable_index(rng, destinations.size())];
                const double straight = cm::norm(network.node(a).position - network.node(b).position);
                if (straight >= minimum && straight <= maximum) { source = a; target = b; break; }
            }
            if (source < 0) continue;
            RouteRequest request;
            request.source_node = source;
            request.target_node = target;
            request.mode = mode;
            request.closed_edges = closed_edges;
            best.edges = network.request_route(request).edge_ids;
        }
        routes[index] = std::move(best);
    }
    invalid += static_cast<int>(std::count_if(routes.begin(), routes.end(), [](const auto& r) { return r.edges.empty(); }));
    routes.erase(std::remove_if(routes.begin(), routes.end(), [](const auto& r) { return r.edges.empty(); }), routes.end());
    return routes;
}

std::string normalized_name(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    value.erase(std::remove_if(value.begin(), value.end(), [](unsigned char c) {
        return std::isspace(c) || c == '-' || c == '_';
    }), value.end());
    return value;
}

RouteTemplate make_tourist_template(const BelgradeNetwork& network, const std::string& path,
                                    const std::unordered_set<int>& closed_edges,
                                    const std::vector<int>& spawn_nodes,
                                    const std::vector<int>& destination_nodes,
                                    const TouristItineraryConfig& itinerary,
                                    std::ostream* log) {
    RouteTemplate result;
    result.mode = itinerary.mode;
    result.tourist = true;
    if (!itinerary.predefined_order)
        throw std::invalid_argument("optimized tourist order is reserved for a future phase");
    if (itinerary.preference == RoutePreference::CongestionAwareTime &&
        itinerary.observed_travel_seconds.empty() && itinerary.observed_delays.empty())
        throw std::invalid_argument("congestion-aware tourist routing requires observed edge travel times");
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open " + path);
    std::string line;
    std::getline(input, line);
    struct Attraction {
        std::string id;
        std::string name;
        int node = -1;
        double visit_seconds = 0;
    };
    std::vector<Attraction> attractions;
    cm::Projection projection;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto cells = split_csv(line);
        if (cells.size() < 5) continue;
        const cm::Vec2 point = projection.to_xy(std::stod(cells[2]), std::stod(cells[3]));
        // Snap only to the mode's main connected component: the geometrically
        // nearest node can be a tiny OSM island from which no route exists.
        const int node = network.nearest_node(point, itinerary.mode, 500.0, true);
        if (node >= 0) {
            attractions.push_back({cells[0], cells[1], node, std::stod(cells[4])});
            if (log) {
                const int nearest_any = network.nearest_node(point, itinerary.mode, 500.0, false);
                *log << "Attraction " << cells[1] << " -> node " << node << " at "
                     << cm::norm(network.node(node).position - point) << " m";
                if (nearest_any >= 0 && nearest_any != node)
                    *log << " (nearest node " << nearest_any << " at "
                         << cm::norm(network.node(nearest_any).position - point)
                         << " m is outside the connected walking network)";
                *log << '\n';
            }
        } else if (log) {
            *log << "Attraction " << cells[1] << " skipped: no connected " << mode_name(itinerary.mode)
                 << " node within 500 m\n";
        }
    }
    if (attractions.size() < 2)
        throw std::runtime_error("tourist catalog needs at least two mode-accessible locations");
    auto find_location = [&](const std::string& name) -> const Attraction& {
        const std::string wanted = normalized_name(name);
        auto found = std::find_if(attractions.begin(), attractions.end(), [&](const Attraction& item) {
            return normalized_name(item.id) == wanted || normalized_name(item.name) == wanted;
        });
        if (found == attractions.end())
            throw std::runtime_error("unknown or mode-inaccessible tourist location: " + name);
        return *found;
    };
    const Attraction& start = itinerary.start_name.empty()
        ? attractions.front() : find_location(itinerary.start_name);
    std::vector<const Attraction*> selected;
    if (itinerary.attraction_names.empty()) {
        for (const auto& item : attractions)
            if (item.node != start.node) selected.push_back(&item);
    } else {
        for (const auto& name : itinerary.attraction_names) selected.push_back(&find_location(name));
    }
    if (selected.empty()) throw std::runtime_error("tourist itinerary needs at least one attraction");
    auto append_leg = [&](int source, int target, double visit_seconds, bool record_attraction) {
        if (source == target)
            throw std::runtime_error("tourist itinerary contains consecutive locations mapped to the same node");
        RouteRequest request;
        request.source_node = source;
        request.target_node = target;
        request.mode = itinerary.mode;
        request.walking_speed_mps = itinerary.walking_speed_mps;
        request.preference = itinerary.preference;
        request.closed_edges = closed_edges;
        request.observed_travel_seconds = itinerary.observed_travel_seconds;
        request.observed_delays = itinerary.observed_delays;
        RoutePlan leg = network.request_route(request);
        if (!leg.found()) throw std::runtime_error("tourist itinerary contains an inaccessible leg");
        if (log) {
            int measured_edges = 0;
            for (int edge_id : leg.edge_ids)
                measured_edges += itinerary.observed_delays.count(edge_id) != 0;
            const char* objective = itinerary.preference == RoutePreference::ShortestDistance
                ? "distance" : itinerary.preference == RoutePreference::ShortestTime
                ? "free-flow time" : "observed time";
            *log << "Tourist route " << source << " -> " << target
                 << ": objective=" << objective << ", edges=" << leg.edge_ids.size()
                 << ", length=" << leg.length_m << " m, free_flow=" << leg.free_flow_seconds
                 << " s, estimated=" << leg.estimated_travel_seconds
                 << " s, measured_edges=" << measured_edges << '\n';
        }
        result.edges.insert(result.edges.end(), leg.edge_ids.begin(), leg.edge_ids.end());
        if (record_attraction)
            result.stops.push_back({static_cast<int>(result.edges.size()) - 1,
                                    std::max(0.0, visit_seconds)});
    };
    int current = !spawn_nodes.empty() ? spawn_nodes.front() : start.node;
    if (current != start.node) append_leg(current, start.node, 0, false);
    for (const Attraction* attraction : selected) {
        const double visit_seconds = itinerary.default_visit_seconds >= 0
            ? itinerary.default_visit_seconds : attraction->visit_seconds;
        append_leg(current, attraction->node, visit_seconds, true);
        current = attraction->node;
    }
    result.attraction_count = static_cast<int>(selected.size());
    int end = -1;
    if (!itinerary.end_name.empty()) end = find_location(itinerary.end_name).node;
    else if (!destination_nodes.empty()) end = destination_nodes.front();
    if (end >= 0 && end != current) {
        RouteRequest request;
        request.source_node = current;
        request.target_node = end;
        request.mode = itinerary.mode;
        request.walking_speed_mps = itinerary.walking_speed_mps;
        request.preference = itinerary.preference;
        request.closed_edges = closed_edges;
        request.observed_travel_seconds = itinerary.observed_travel_seconds;
        request.observed_delays = itinerary.observed_delays;
        RoutePlan leg = network.request_route(request);
        if (!leg.found()) throw std::runtime_error("tourist ending location is inaccessible");
        if (log)
            *log << "Tourist route " << current << " -> " << end
                 << ": final leg, edges=" << leg.edge_ids.size() << ", length=" << leg.length_m
                 << " m, free_flow=" << leg.free_flow_seconds << " s, estimated="
                 << leg.estimated_travel_seconds << " s\n";
        result.edges.insert(result.edges.end(), leg.edge_ids.begin(), leg.edge_ids.end());
    }
    return result;
}

}  // namespace

SignalState signal_state_at(double seconds, int node_id, const SignalPlan& plan) {
    const double cycle = plan.north_south_green_s + plan.clearance_after_ns_s +
                         plan.east_west_green_s + plan.clearance_after_ew_s +
                         plan.pedestrian_green_s + plan.final_clearance_s;
    if (cycle <= 0) return {};
    const double offset = plan.stagger_by_node ? std::fmod(node_id * 17.0, cycle) : 0.0;
    double phase = std::fmod(seconds + offset, cycle);
    if (phase < 0) phase += cycle;
    const double ns_end = plan.north_south_green_s;
    const double ew_start = ns_end + plan.clearance_after_ns_s;
    const double ew_end = ew_start + plan.east_west_green_s;
    const double ped_start = ew_end + plan.clearance_after_ew_s;
    const double ped_end = ped_start + plan.pedestrian_green_s;
    SignalState state;
    state.north_south = phase < ns_end;
    state.east_west = phase >= ew_start && phase < ew_end;
    state.pedestrians = phase >= ped_start && phase < ped_end;
    return state;
}

SignalState signal_state_at(double seconds, int node_id) {
    return signal_state_at(seconds, node_id, SignalPlan{});
}

namespace {
BelgradeResult run_on_network(const BelgradeNetwork& network, const BelgradeConfig& config,
                              std::ostream* log, double load_seconds);
}  // namespace

BelgradeResult run_belgrade(const BelgradeConfig& config, std::ostream* log) {
    auto load_start = Clock::now();
    BelgradeNetwork network;
    network.load(config.data_dir, config.network_options);
    const double load_seconds = std::chrono::duration<double>(Clock::now() - load_start).count();
    return run_on_network(network, config, log, load_seconds);
}

BelgradeResult run_belgrade(const BelgradeNetwork& network, const BelgradeConfig& config, std::ostream* log) {
    return run_on_network(network, config, log, 0.0);
}

namespace {
BelgradeResult run_on_network(const BelgradeNetwork& network, const BelgradeConfig& config,
                              std::ostream* log, double load_seconds) {
    const double signal_cycle = config.signal_plan.north_south_green_s +
        config.signal_plan.clearance_after_ns_s + config.signal_plan.east_west_green_s +
        config.signal_plan.clearance_after_ew_s + config.signal_plan.pedestrian_green_s +
        config.signal_plan.final_clearance_s;
    bool valid_speeds = true;
    for (const auto& speed : config.speeds)
        valid_speeds &= speed.mean_mps > 0 && speed.standard_deviation_mps >= 0 &&
                        speed.minimum_mps > 0 && speed.maximum_mps >= speed.minimum_mps;
    if (config.dt < kMinimumTimeStepSeconds || config.dt > kMaximumTimeStepSeconds)
        throw std::invalid_argument("Belgrade time_step_seconds must be between 0.05 and 0.50 seconds; it is a numerical integration step, not playback speed");
    if (config.cars < 0 || config.bicycles < 0 || config.pedestrians < 0 || config.tourists < 0 ||
        config.steps < 1 || config.csv_stride < 1 ||
        config.route_templates_per_mode < 1 || config.demand_multiplier < 0 ||
        signal_cycle <= 0 || !valid_speeds)
        throw std::invalid_argument("invalid Belgrade simulation configuration");
    const PedestrianFlowModel& flow = config.pedestrian_flow;
    bool valid_widths = flow.default_width_m > 0;
    for (const auto& [name, width] : flow.width_by_highway) valid_widths &= std::isfinite(width) && width > 0;
    if (!(flow.gamma > 0) || !(flow.jam_density > 0) || !(flow.minimum_area_length_m > 0) ||
        flow.minimum_speed_factor < 0 || flow.minimum_speed_factor > 1 || !valid_widths)
        throw std::invalid_argument("invalid pedestrian_flow configuration (gamma, jam_density, "
                                    "minimum_area_length_m and widths must be positive; "
                                    "minimum_speed_factor must be in [0, 1])");

    BelgradeResult result;
    result.metrics.load_seconds = load_seconds;
    result.nodes = network.node_count();
    result.directed_edges = network.edge_count();
    result.signals = network.signal_count();

    auto route_start = Clock::now();
    std::vector<RouteTemplate> templates;
    cm::Vec2 center;
    const cm::Vec2* center_ptr = nullptr;
    if (config.center_radius_m > 0) {
        center = cm::Projection{}.to_xy(config.center_lat, config.center_lon);
        center_ptr = &center;
    }
    for (Mode mode : {Mode::Car, Mode::Bicycle, Mode::Pedestrian}) {
        const int slot = mode == Mode::Car ? 0 : mode == Mode::Bicycle ? 1 : 2;
        // No background agents of this mode: no templates needed (this also
        // lets pedestrian-only networks run, and saves routing time).
        const int population = slot == 0 ? config.cars : slot == 1 ? config.bicycles : config.pedestrians;
        if (population == 0) continue;
        auto generated = make_templates(network, mode, config.route_templates_per_mode,
                                        config.seed, config.closed_edges, center_ptr,
                                        config.center_radius_m, config.spawn_nodes[slot],
                                        config.destination_nodes[slot], result.metrics.invalid_routes,
                                        config.background_routes_in_main_component);
        templates.insert(templates.end(), std::make_move_iterator(generated.begin()),
                         std::make_move_iterator(generated.end()));
    }
    if (config.tourists > 0) {
        if (config.attractions_path.empty()) throw std::invalid_argument("tourists require attractions_path");
        templates.push_back(make_tourist_template(network, config.attractions_path, config.closed_edges,
                                                  config.spawn_nodes[3], config.destination_nodes[3],
                                                  config.tourist_itinerary, log));
    }
    result.metrics.route_seconds = std::chrono::duration<double>(Clock::now() - route_start).count();
    const int total_population = config.cars + config.bicycles + config.pedestrians + config.tourists;
    if (templates.empty() && total_population > 0) throw std::runtime_error("no valid routes could be generated");
    result.metrics.route_templates = static_cast<int>(templates.size());

    std::vector<int> templates_by_mode[3];
    std::vector<int> tourist_templates;
    for (int i = 0; i < static_cast<int>(templates.size()); ++i) {
        if (templates[i].tourist) { tourist_templates.push_back(i); continue; }
        int slot = templates[i].mode == Mode::Car ? 0 : templates[i].mode == Mode::Bicycle ? 1 : 2;
        templates_by_mode[slot].push_back(i);
    }

    cm::CrowdParams crowd_params;
    crowd_params.dt = config.dt;
    crowd_params.neighbor_dist = 4.0;
    crowd_params.max_neighbors = 16;
    crowd_params.time_horizon = 2.5;
    cm::CrowdSim crowd(crowd_params);

    std::vector<MobileAgent> agents;
    agents.reserve(static_cast<size_t>(config.cars + config.bicycles + config.pedestrians + config.tourists));
    std::mt19937_64 rng(config.seed);
    auto add_agents = [&](Mode mode, int count, float radius, bool tourist = false) {
        int slot = mode == Mode::Car ? 0 : mode == Mode::Bicycle ? 1 : 2;
        const int population_slot = tourist ? 3 : slot;
        const auto& pool = tourist ? tourist_templates : templates_by_mode[slot];
        if (pool.empty() && count > 0) throw std::runtime_error("mode has no valid routes");
        if (count == 0) return;
        const auto& speed = config.speeds[population_slot];
        const double duration_minutes = config.steps * config.dt / 60.0;
        double rate = config.arrival_rates_per_minute[population_slot] * config.demand_multiplier;
        if (rate <= 0 && duration_minutes > 0) rate = count / duration_minutes;
        const double arrivals_per_second = std::max(1.0e-9, rate / 60.0);
        double next_departure = 0;
        for (int i = 0; i < count; ++i) {
            int route_id = pool[portable_index(rng, pool.size())];
            MobileAgent agent;
            agent.id = static_cast<int>(agents.size());
            agent.mode = mode;
            agent.route = route_id;
            agent.tourist = tourist;
            agent.desired_speed = static_cast<float>(std::clamp(
                portable_normal(rng, speed.mean_mps, speed.standard_deviation_mps),
                speed.minimum_mps, speed.maximum_mps));
            agent.radius = radius;
            if (config.population_mode == PopulationMode::Initial) {
                agent.depart = 0;
            } else {
                next_departure += portable_exponential(rng, arrivals_per_second);
                agent.depart = next_departure;
            }
            int first_edge = templates[route_id].edges.front();
            agent.lane = mode == Mode::Pedestrian ? 0 :
                         i % std::max(1, static_cast<int>(network.edge(first_edge).lanes));
            if (mode == Mode::Pedestrian) {
                int edge = templates[route_id].edges.front();
                agent.crowd_id = crowd.add_agent(network.node(network.edge(edge).from).position,
                                                 radius, agent.desired_speed);
                crowd.set_active(agent.crowd_id, false);
            }
            agents.push_back(agent);
        }
    };
    add_agents(Mode::Car, config.cars, 2.2f);
    add_agents(Mode::Bicycle, config.bicycles, 0.65f);
    add_agents(Mode::Pedestrian, config.pedestrians, 0.28f);
    add_agents(config.tourist_itinerary.mode, config.tourists,
               config.tourist_itinerary.mode == Mode::Bicycle ? 0.65f : 0.28f, true);

    result.metrics.cars.configured = config.cars;
    result.metrics.bicycles.configured = config.bicycles;
    result.metrics.pedestrians.configured = config.pedestrians;
    result.metrics.tourists.configured = config.tourists;

    // An empty csv_path is headless mode: no trajectories.csv (the largest output).
    std::ofstream csv;
    if (!config.csv_path.empty()) {
        std::filesystem::path csv_path(config.csv_path);
        if (!csv_path.parent_path().empty()) std::filesystem::create_directories(csv_path.parent_path());
        csv.open(config.csv_path);
        if (!csv) throw std::runtime_error("cannot write " + config.csv_path);
        csv << "step,time,id,type,x,y,speed,active,finished,edge,lane\n";
    }

    std::ofstream replay;
    if (!config.replay_path.empty()) {
        replay.open(config.replay_path);
        if (!replay) throw std::runtime_error("cannot write " + config.replay_path);
        replay << "time,id,x,y,edge,from_x,from_y,to_x,to_y,speed,density,wait,visit,state,stop,departure,completion\n";
        replay << std::fixed << std::setprecision(4);
    }
    std::ofstream congestion;
    const bool snapshots_enabled = config.congestion_snapshot_interval_s > 0 &&
        (!config.congestion_snapshots_path.empty() || config.collect_delays);
    if (!config.congestion_snapshots_path.empty() && config.congestion_snapshot_interval_s > 0) {
        const std::filesystem::path snapshot_path(config.congestion_snapshots_path);
        if (!snapshot_path.parent_path().empty())
            std::filesystem::create_directories(snapshot_path.parent_path());
        congestion.open(config.congestion_snapshots_path);
        if (!congestion) throw std::runtime_error("cannot write " + config.congestion_snapshots_path);
        congestion << "time_s,interval_s,edge_id,from,to,length_m,allowed_modes,cars,bicycles,pedestrians,"
                      "estimated_car_s,estimated_bicycle_s,estimated_pedestrian_s,car_density_per_km_lane,"
                      "bicycle_density_per_km,pedestrian_density_per_km,mean_speed_mps,car_wait_s,"
                      "bicycle_wait_s,pedestrian_wait_s,signal_delay_s,closed,car_traversals,bicycle_traversals,"
                      "pedestrian_traversals,car_delay_s,bicycle_delay_s,pedestrian_delay_s,"
                      "walkway_width_m,pedestrian_density_per_m2,pedestrian_mean_speed_mps,"
                      "pedestrian_speed_factor\n";
        // Provenance sidecar: lets a later run refuse to plan with its own future.
        std::ofstream meta(config.congestion_snapshots_path + ".meta");
        if (!meta) throw std::runtime_error("cannot write " + config.congestion_snapshots_path + ".meta");
        meta << "format_version=2\n"
             << "scenario=" << config.scenario_name << '\n'
             << "seed=" << config.seed << '\n'
             << "duration_s=" << config.steps * config.dt << '\n'
             << "dt=" << config.dt << '\n'
             << "demand_multiplier=" << config.demand_multiplier << '\n'
             << "pedestrian_flow_model=" << (flow.enabled ? "weidmann" : "off") << '\n';
    }

    std::vector<float> next_speed(agents.size(), 0);
    std::vector<float> leader_gap(agents.size(), std::numeric_limits<float>::infinity());
    std::vector<int> order;
    order.reserve(agents.size());
    IntersectionTransferController intersection_controller;
    std::unordered_map<uint64_t, float> entry_progress;
    entry_progress.reserve(agents.size() * 2);
    std::unordered_map<int, EdgeAccumulator> edge_stats;
    edge_stats.reserve(templates.size() * 32);
    auto finish_edge = [&](MobileAgent& agent, int edge_id, double time) {
        auto& stat = edge_stats[edge_id];
        const int slot = mode_slot(agent.mode);
        const double traversal = std::max(config.dt, time - agent.edge_enter_time);
        const NetworkEdge& edge = network.edge(edge_id);
        double own_speed = agent.desired_speed;
        if (agent.mode != Mode::Pedestrian) own_speed = std::min(own_speed, edge.speed_mps);
        const double own_free_flow = edge.length_m / std::max(0.1, own_speed);
        ++stat.traversals[slot];
        ++stat.interval_traversals[slot];
        // Not clamped per traversal: noise around zero must average out.
        stat.interval_delay_seconds[slot] += traversal - own_free_flow;
        if (config.separate_tourist_delays && agent.mode == Mode::Pedestrian && !agent.tourist) {
            ++stat.background_walks;
            stat.background_delay += traversal - own_free_flow;
        }
        stat.traversal_seconds += traversal;
        stat.wait_seconds += agent.edge_wait_seconds;
        agent.edge_wait_seconds = 0;
        agent.edge_enter_time = time;
    };
    auto begin_tourist_visit = [&](MobileAgent& agent, const RouteTemplate& route, double time) {
        if (!agent.tourist || agent.next_stop >= route.stops.size() ||
            route.stops[agent.next_stop].after_edge != agent.route_pos) return false;
        ++agent.attractions_visited;
        ++result.metrics.tourist_attractions_visited;
        ++result.metrics.tourist_legs_completed;
        result.metrics.tourist_leg_travel_seconds +=
            std::max(0.0, time - std::max(agent.leg_start_time, agent.depart));
        const double visit = route.stops[agent.next_stop].visit_seconds;
        agent.visit_seconds += visit;
        agent.visit_until = time + visit;
        return true;
    };
    // Walkable area of every physical segment for the pedestrian density model.
    std::vector<double> class_width(network.highway_classes().size(), flow.default_width_m);
    for (size_t k = 0; k < class_width.size(); ++k)
        class_width[k] = walkway_width_m(network.highway_classes()[k], flow);
    std::vector<float> segment_width(static_cast<size_t>(network.segment_count()), 0.0f);
    std::vector<float> segment_area(static_cast<size_t>(network.segment_count()), 0.0f);
    for (int edge_id = 0; edge_id < network.edge_count(); ++edge_id) {
        const NetworkEdge& edge = network.edge(edge_id);
        if (edge.segment < 0 || segment_area[static_cast<size_t>(edge.segment)] > 0) continue;
        const double width = class_width[edge.highway];
        segment_width[static_cast<size_t>(edge.segment)] = static_cast<float>(width);
        segment_area[static_cast<size_t>(edge.segment)] =
            static_cast<float>(std::max(edge.length_m, flow.minimum_area_length_m) * width);
    }
    std::vector<int> segment_pedestrians(static_cast<size_t>(network.segment_count()), 0);
    std::vector<int> touched_segments;
    auto segment_density = [&](int edge_id) {
        const int segment = network.edge(edge_id).segment;
        if (segment < 0) return 0.0;
        return segment_pedestrians[static_cast<size_t>(segment)] /
               std::max(1.0e-6, static_cast<double>(segment_area[static_cast<size_t>(segment)]));
    };
    auto pedestrian_speed_factor = [&](int edge_id) {
        if (!flow.enabled) return 1.0;
        return weidmann_speed_factor(segment_density(edge_id), flow.gamma, flow.jam_density,
                                     flow.minimum_speed_factor);
    };
    // Pedestrian spawn check grid (1 m cells): replaces a scan over all agents
    // for every waiting pedestrian, which was O(waiting x active) per step.
    std::unordered_map<int64_t, std::vector<int>> spawn_grid;
    auto spawn_cell = [](const cm::Vec2& point, int dx, int dy) {
        const int64_t cx = static_cast<int64_t>(std::floor(point.x)) + dx;
        const int64_t cy = static_cast<int64_t>(std::floor(point.y)) + dy;
        // Unsigned shift: well defined for negative coordinates too.
        return static_cast<int64_t>((static_cast<uint64_t>(cx) << 32) ^
                                    (static_cast<uint64_t>(cy) & 0xffffffffULL));
    };
    auto simulation_start = Clock::now();
    if (config.profile_phases)
        result.metrics.initialization_seconds = std::chrono::duration<double>(simulation_start - route_start).count();
    const auto stamp = [&] { return config.profile_phases ? Clock::now() : Clock::time_point{}; };
    const auto add_time = [&](Clock::time_point start, double& seconds) {
        if (config.profile_phases) seconds += std::chrono::duration<double>(Clock::now() - start).count();
    };
    // Kept between steps, so that a step does not allocate their buckets again.
    std::unordered_map<int, std::pair<int, int>> occupancy;
    std::unordered_map<int, std::array<double, 5>> live_metrics;
    CsvRow row;
#ifdef _OPENMP
    const bool parallel = !omp_in_parallel() && omp_get_max_threads() > 1;
#else
    const bool parallel = false;
#endif
    double next_snapshot_time = 0;
    double last_snapshot_time = -1.0e30;

    for (int step = 0; step <= config.steps; ++step) {
        double time = step * config.dt;
        entry_progress.clear();
        for (const auto& agent : agents) {
            if (!agent.active || agent.mode == Mode::Pedestrian) continue;
            int edge = templates[agent.route].edges[agent.route_pos];
            auto [it, inserted] = entry_progress.emplace(lane_key(edge, agent.lane), agent.progress);
            if (!inserted) it->second = std::min(it->second, agent.progress);
        }
        // Spawn clearance check. A few waiting pedestrians: scan the active
        // pedestrians (as before). Many (e.g. thousands departing at t = 0):
        // switch to a 1 m grid, avoiding O(waiting x active) work per step.
        bool spawn_list_ready = false, spawn_grid_ready = false;
        int spawn_checks = 0;
        std::vector<int> spawn_active;
        for (auto& agent : agents) {
            if (!agent.active && !agent.done && time >= agent.depart) {
                auto& counters = counters_for(result.metrics, agent);
                if (!agent.generated) {
                    agent.generated = true;
                    ++counters.generated;
                    ++counters.waiting_to_enter;
                }
                if (agent.mode != Mode::Pedestrian) {
                    int first_edge = templates[agent.route].edges.front();
                    auto occupied = entry_progress.find(lane_key(first_edge, agent.lane));
                    if (occupied != entry_progress.end() && occupied->second < 8.0f) continue;
                    entry_progress[lane_key(first_edge, agent.lane)] = 0.0f;
                } else {
                    if (!spawn_list_ready) {
                        for (int k = 0; k < static_cast<int>(agents.size()); ++k)
                            if (agents[k].active && agents[k].mode == Mode::Pedestrian) spawn_active.push_back(k);
                        spawn_list_ready = true;
                    }
                    if (!spawn_grid_ready && ++spawn_checks > 16) {
                        spawn_grid.clear();
                        for (int k : spawn_active)
                            spawn_grid[spawn_cell(crowd.position(agents[k].crowd_id), 0, 0)].push_back(k);
                        spawn_grid_ready = true;
                    }
                    const cm::Vec2 spawn = crowd.position(agent.crowd_id);
                    bool occupied = false;
                    auto blocks = [&](int k) {
                        const auto& other = agents[static_cast<size_t>(k)];
                        return cm::norm(spawn - crowd.position(other.crowd_id)) < agent.radius + other.radius + 0.1;
                    };
                    if (spawn_grid_ready) {
                        for (int dx = -1; dx <= 1 && !occupied; ++dx)
                            for (int dy = -1; dy <= 1 && !occupied; ++dy) {
                                auto cell = spawn_grid.find(spawn_cell(spawn, dx, dy));
                                if (cell == spawn_grid.end()) continue;
                                for (int k : cell->second) if (blocks(k)) { occupied = true; break; }
                            }
                    } else {
                        for (int k : spawn_active) if (blocks(k)) { occupied = true; break; }
                    }
                    if (occupied) continue;
                    spawn_active.push_back(agent.id);
                    if (spawn_grid_ready) spawn_grid[spawn_cell(spawn, 0, 0)].push_back(agent.id);
                }
                agent.active = true;
                counters.waiting_to_enter = std::max(0, counters.waiting_to_enter - 1);
                ++counters.active;
                counters.peak_active = std::max(counters.peak_active, counters.active);
                agent.edge_enter_time = time;
                agent.edge_wait_seconds = 0;
                if (agent.tourist) agent.leg_start_time = time;
                if (agent.mode == Mode::Pedestrian) crowd.set_active(agent.crowd_id, true);
            }
        }

        for (auto& agent : agents) {
            if (!agent.active || !agent.tourist || agent.visit_until < 0 || time < agent.visit_until) continue;
            agent.visit_until = -1;
            ++agent.next_stop;
            agent.leg_start_time = time;
            // The next edge starts after the visit; otherwise the visit duration
            // would be counted as travel/congestion time of that edge.
            agent.edge_enter_time = time;
            agent.edge_wait_seconds = 0;
        }

        const auto occupancy_start = stamp();
        const bool final_partial = step == config.steps && time > last_snapshot_time + config.dt * 0.5;
        const bool snapshot = snapshots_enabled && (time + config.dt * 0.5 >= next_snapshot_time || final_partial);
        const bool need_live = !config.reuse_step_storage ||
            (snapshot && (congestion.is_open() || config.keep_snapshots_in_memory));
        if (!config.reuse_step_storage) occupancy.clear();
        if (need_live) live_metrics.clear();
        for (const auto& agent : agents) {
            if (!agent.active) continue;
            const int edge_id = templates[agent.route].edges[agent.route_pos];
            if (config.reuse_step_storage) {
                auto& stat = edge_stats[edge_id];
                if (stat.last_step != step) {
                    stat.last_step = step;
                    stat.present = stat.queued = 0;
                }
                ++stat.present;
                if (agent.speed < 0.15f) ++stat.queued;
                stat.maximum_occupancy = std::max(stat.maximum_occupancy,stat.present);
                stat.maximum_queue = std::max(stat.maximum_queue,stat.queued);
            } else {
                auto& counts = occupancy[edge_id];
                ++counts.first;
                if (agent.speed < 0.15f) ++counts.second;
            }
            if (!need_live) continue;
            auto& live = live_metrics[edge_id];
            ++live[mode_slot(agent.mode)];
            live[3] += agent.speed;
            if (agent.mode == Mode::Pedestrian) live[4] += agent.speed;
        }
        for (int segment : touched_segments) segment_pedestrians[static_cast<size_t>(segment)] = 0;
        touched_segments.clear();
        for (const auto& agent : agents) {
            if (!agent.active || agent.mode != Mode::Pedestrian) continue;
            const int segment = network.edge(templates[agent.route].edges[agent.route_pos]).segment;
            if (segment < 0) continue;
            if (segment_pedestrians[static_cast<size_t>(segment)]++ == 0) touched_segments.push_back(segment);
        }
        for (const auto& [edge_id, counts] : occupancy) {
            auto& stat = edge_stats[edge_id];
            stat.maximum_occupancy = std::max(stat.maximum_occupancy, counts.first);
            stat.maximum_queue = std::max(stat.maximum_queue, counts.second);
        }

        add_time(occupancy_start, result.metrics.occupancy_seconds);
        // Snapshot at every interval and once more at the end, so traversals in
        // a final partial interval are not lost.
        if (snapshot) {
            last_snapshot_time = time;
            if (config.collect_delays) {
                const auto delay_start = stamp();
                if (config.separate_tourist_delays) {
                    for (const auto& [edge_id, stat] : edge_stats) {
                        if (!stat.background_walks) continue;
                        auto& sum = result.background_walking_delays[edge_id];
                        sum.mean_delay_seconds += std::max(0.0, stat.background_delay);
                        sum.samples += stat.background_walks;
                    }
                }
                // The aggregation load_congestion_delays() does on the CSV file.
                for (auto& [edge_id, stat] : edge_stats)
                    for (int m = 0; m < 3; ++m) {
                        const int samples = stat.interval_traversals[m];
                        if (samples <= 0) continue;
                        auto& sum = result.observed_delays[static_cast<size_t>(m)][edge_id];
                        sum.mean_delay_seconds += std::max(0.0, stat.interval_delay_seconds[m]);
                        sum.samples += samples;
                    }
                add_time(delay_start, result.metrics.delay_seconds);
            }
            if (!congestion.is_open() && !config.keep_snapshots_in_memory) {
                for (auto& item : edge_stats) item.second.reset_interval();
                next_snapshot_time += config.congestion_snapshot_interval_s;
            } else {
            std::unordered_set<int> relevant;
            for (const auto& item : live_metrics) relevant.insert(item.first);
            for (const auto& item : edge_stats) relevant.insert(item.first);
            for (int edge_id : config.closed_edges) relevant.insert(edge_id);
            std::vector<int> edge_ids(relevant.begin(), relevant.end());
            std::sort(edge_ids.begin(), edge_ids.end());
            for (int edge_id : edge_ids) {
                if (edge_id < 0 || edge_id >= network.edge_count()) continue;
                const auto& edge = network.edge(edge_id);
                const auto live_it = live_metrics.find(edge_id);
                const std::array<double, 5> live = live_it == live_metrics.end()
                    ? std::array<double, 5>{{0, 0, 0, 0, 0}} : live_it->second;
                const auto stat_it = edge_stats.find(edge_id);
                EdgeAccumulator empty_stat;
                EdgeAccumulator& stat = stat_it == edge_stats.end() ? empty_stat : stat_it->second;
                EdgeSnapshot snapshot;
                snapshot.time_seconds = time;
                snapshot.interval_seconds = config.congestion_snapshot_interval_s;
                snapshot.edge_id = edge_id; snapshot.from = edge.from; snapshot.to = edge.to;
                snapshot.length_m = edge.length_m; snapshot.allowed_modes = edge.allowed_modes;
                snapshot.cars = static_cast<int>(live[0]);
                snapshot.bicycles = static_cast<int>(live[1]);
                snapshot.pedestrians = static_cast<int>(live[2]);
                // Free-flow estimate plus the mean delay observed in this interval
                // (previously these columns were free-flow constants only).
                double mean_delay[3] = {0, 0, 0};
                for (int m = 0; m < 3; ++m)
                    if (stat.interval_traversals[m] > 0)
                        mean_delay[m] = stat.interval_delay_seconds[m] / stat.interval_traversals[m];
                snapshot.car_traversals = stat.interval_traversals[0];
                snapshot.bicycle_traversals = stat.interval_traversals[1];
                snapshot.pedestrian_traversals = stat.interval_traversals[2];
                snapshot.car_delay_seconds = mean_delay[0];
                snapshot.bicycle_delay_seconds = mean_delay[1];
                snapshot.pedestrian_delay_seconds = mean_delay[2];
                snapshot.estimated_car_seconds =
                    edge.length_m / std::max(0.1, edge.speed_mps) + std::max(0.0, mean_delay[0]);
                snapshot.estimated_bicycle_seconds =
                    edge.length_m / std::max(0.1, std::min(edge.speed_mps, 5.0)) + std::max(0.0, mean_delay[1]);
                snapshot.estimated_pedestrian_seconds = edge.length_m / 1.35 + std::max(0.0, mean_delay[2]);
                const double km = std::max(0.001, edge.length_m / 1000.0);
                snapshot.car_density_per_km_lane = live[0] / (km * std::max(1, edge.lanes));
                snapshot.bicycle_density_per_km = live[1] / km;
                snapshot.pedestrian_density_per_km = live[2] / km;
                const double active = live[0] + live[1] + live[2];
                snapshot.mean_speed_mps = active > 0 ? live[3] / active : 0;
                // Waits are per interval (previously cumulative since t = 0).
                snapshot.car_wait_seconds = stat.interval_wait_seconds[0];
                snapshot.bicycle_wait_seconds = stat.interval_wait_seconds[1];
                snapshot.pedestrian_wait_seconds = stat.interval_wait_seconds[2];
                snapshot.signal_delay_seconds = stat.interval_signal_delay_seconds;
                snapshot.closed = config.closed_edges.count(edge_id) != 0;
                if (edge.segment >= 0) snapshot.walkway_width_m = segment_width[static_cast<size_t>(edge.segment)];
                snapshot.pedestrian_density_per_m2 = segment_density(edge_id);
                snapshot.pedestrian_mean_speed_mps = live[2] > 0 ? live[4] / live[2] : 0;
                snapshot.pedestrian_speed_factor = pedestrian_speed_factor(edge_id);
                stat.reset_interval();
                if (config.keep_snapshots_in_memory) result.congestion_snapshots.push_back(snapshot);
                if (!congestion.is_open()) continue;
                row.clear();
                row.add(snapshot.time_seconds).add(snapshot.interval_seconds).add(snapshot.edge_id).add(snapshot.from);
                row.add(snapshot.to).add(snapshot.length_m).add(static_cast<int>(snapshot.allowed_modes)).add(snapshot.cars);
                row.add(snapshot.bicycles).add(snapshot.pedestrians).add(snapshot.estimated_car_seconds).add(snapshot.estimated_bicycle_seconds);
                row.add(snapshot.estimated_pedestrian_seconds).add(snapshot.car_density_per_km_lane).add(snapshot.bicycle_density_per_km).add(snapshot.pedestrian_density_per_km);
                row.add(snapshot.mean_speed_mps).add(snapshot.car_wait_seconds).add(snapshot.bicycle_wait_seconds).add(snapshot.pedestrian_wait_seconds);
                row.add(snapshot.signal_delay_seconds).add(static_cast<int>(snapshot.closed)).add(snapshot.car_traversals).add(snapshot.bicycle_traversals);
                row.add(snapshot.pedestrian_traversals).add(snapshot.car_delay_seconds).add(snapshot.bicycle_delay_seconds).add(snapshot.pedestrian_delay_seconds);
                row.add(snapshot.walkway_width_m).add(snapshot.pedestrian_density_per_m2).add(snapshot.pedestrian_mean_speed_mps).add(snapshot.pedestrian_speed_factor);
                row.write_line(congestion);
            }
            next_snapshot_time += config.congestion_snapshot_interval_s;
            }
        }

        if (csv.is_open() && step % config.csv_stride == 0) {
            for (const auto& agent : agents) {
                if (!agent.generated) continue;
                const auto& route = templates[agent.route].edges;
                cm::Vec2 position;
                int edge = -1;
                if (agent.done) {
                    edge = route.back();
                    position = network.node(network.edge(edge).to).position;
                } else if (agent.mode == Mode::Pedestrian) {
                    edge = route[std::min(agent.route_pos, static_cast<int>(route.size()) - 1)];
                    position = crowd.position(agent.crowd_id);
                } else {
                    edge = route[agent.route_pos];
                    position = edge_position(network, edge, agent.progress);
                }
                csv << step << ',' << std::fixed << std::setprecision(2) << time << ',' << agent.id << ','
                    << (agent.tourist ? "tourist" : mode_name(agent.mode)) << ','
                    << std::setprecision(3) << position.x << ',' << position.y << ','
                    << agent.speed << ',' << agent.active << ',' << agent.done << ',' << edge << ','
                    << agent.lane << '\n';
            }
        }
        if (step == config.steps) break;

        std::fill(leader_gap.begin(), leader_gap.end(), std::numeric_limits<float>::infinity());
        order.clear();
        for (int i = 0; i < static_cast<int>(agents.size()); ++i)
            if (agents[i].active && agents[i].mode != Mode::Pedestrian) order.push_back(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            int ea = templates[agents[a].route].edges[agents[a].route_pos];
            int eb = templates[agents[b].route].edges[agents[b].route_pos];
            return std::tie(ea, agents[a].lane, agents[a].progress) <
                   std::tie(eb, agents[b].lane, agents[b].progress);
        });
        for (size_t k = 1; k < order.size(); ++k) {
            int follower = order[k - 1], leader = order[k];
            int ef = templates[agents[follower].route].edges[agents[follower].route_pos];
            int el = templates[agents[leader].route].edges[agents[leader].route_pos];
            if (ef == el && agents[follower].lane == agents[leader].lane)
                leader_gap[follower] = agents[leader].progress - agents[follower].progress -
                                       agents[leader].radius - agents[follower].radius;
        }

        const auto update_vehicle = [&](int i) {
            const auto& agent = agents[i];
            if (!agent.active || agent.mode == Mode::Pedestrian) { next_speed[i] = 0; return; }
            if (agent.tourist && agent.visit_until > time) { next_speed[i] = 0; return; }
            int edge_id = templates[agent.route].edges[agent.route_pos];
            const NetworkEdge& edge = network.edge(edge_id);
            float target = std::min(agent.desired_speed, static_cast<float>(edge.speed_mps));
            if (std::isfinite(leader_gap[i])) {
                float safe = 2.0f + agent.speed * 1.1f;
                if (leader_gap[i] < safe) target = std::min(target, std::sqrt(std::max(0.0f, 4.0f * (leader_gap[i] - 0.5f))));
            }
            if (network.node(edge.to).signal &&
                !movement_green(network, edge_id, time, agent.mode, config.signal_plan)) {
                float stop_distance = static_cast<float>(edge.length_m) - agent.progress - 2.5f;
                target = std::min(target, std::sqrt(std::max(0.0f, 5.0f * stop_distance)));
            }
            float acceleration = agent.mode == Mode::Car ? 2.0f : 1.1f;
            float braking = agent.mode == Mode::Car ? 4.5f : 2.2f;
            next_speed[i] = std::clamp(target, agent.speed - braking * static_cast<float>(config.dt),
                                       agent.speed + acceleration * static_cast<float>(config.dt));
        };
        const int agent_count = static_cast<int>(agents.size());
        if (parallel) {
#pragma omp parallel for schedule(static)
            for (int i = 0; i < agent_count; ++i) update_vehicle(i);
        } else {
            for (int i = 0; i < agent_count; ++i) update_vehicle(i);
        }

        intersection_controller.begin_step();
        for (int i : order) {
            auto& agent = agents[i];
            if (agent.tourist && agent.visit_until > time) {
                agent.speed = 0;
                continue;
            }
            agent.speed = next_speed[i];
            const auto& route = templates[agent.route].edges;
            int edge_id = route[agent.route_pos];
            const NetworkEdge& edge = network.edge(edge_id);
            float proposed = agent.progress + agent.speed * static_cast<float>(config.dt);
            if (proposed < edge.length_m) { agent.progress = proposed; continue; }
            int node = edge.to;
            const bool green = movement_green(network, edge_id, time, agent.mode, config.signal_plan);
            if (!green) {
                agent.progress = std::min(agent.progress, std::max(0.0f, static_cast<float>(edge.length_m) - 2.5f));
                agent.speed = 0;
                if (!agent.red_waiting) { ++result.metrics.red_stops; agent.red_waiting = true; }
                continue;
            }
            agent.red_waiting = false;
            if (!agent.stop_edge_finished && begin_tourist_visit(agent, templates[agent.route], time)) {
                finish_edge(agent, edge_id, time);
                agent.stop_edge_finished = true;
                agent.progress = static_cast<float>(edge.length_m);
                agent.speed = 0;
                continue;
            }
            const int outgoing_edge = agent.route_pos + 1 < static_cast<int>(route.size())
                                          ? route[agent.route_pos + 1] : -1;
            IntersectionTransfer transfer{i, node, edge_id, outgoing_edge, agent.mode, time};
            if (!intersection_controller.try_transfer(transfer, true)) {
                agent.progress = std::min(agent.progress, std::max(0.0f, static_cast<float>(edge.length_m) - 1.5f));
                agent.speed = 0;
                continue;
            }
            if (agent.route_pos + 1 < static_cast<int>(route.size())) {
                int next_edge = route[agent.route_pos + 1];
                int next_lane = std::min(agent.lane, std::max(0, static_cast<int>(network.edge(next_edge).lanes) - 1));
                auto occupied = entry_progress.find(lane_key(next_edge, next_lane));
                if (occupied != entry_progress.end() && occupied->second < 7.0f) {
                    agent.progress = std::min(agent.progress, std::max(0.0f, static_cast<float>(edge.length_m) - 1.5f));
                    agent.speed = 0;
                    continue;
                }
            }
            ++result.metrics.intersection_transfers;
            float overflow = proposed - static_cast<float>(edge.length_m);
            if (!agent.stop_edge_finished) finish_edge(agent, edge_id, time);
            agent.stop_edge_finished = false;
            ++agent.route_pos;
            if (agent.route_pos >= static_cast<int>(route.size())) {
                agent.done = true; agent.active = false; agent.speed = 0;
                agent.completion_time = time;
                auto& counters = counters_for(result.metrics, agent);
                counters.active = std::max(0, counters.active - 1);
                ++counters.completed;
                ++counters.removed;
                if (agent.tourist) {
                    ++result.metrics.completed_tourists;
                    result.metrics.tourist_travel_seconds +=
                        std::max(0.0, time - agent.depart - agent.visit_seconds);
                    result.metrics.tourist_wait_seconds += agent.total_wait_seconds;
                } else if (agent.mode == Mode::Car) ++result.metrics.completed_cars;
                else ++result.metrics.completed_bicycles;
            } else {
                agent.progress = std::min(overflow,
                    static_cast<float>(network.edge(route[agent.route_pos]).length_m * 0.5));
                agent.lane = std::min(agent.lane,
                    std::max(0, static_cast<int>(network.edge(route[agent.route_pos]).lanes) - 1));
                auto [it, inserted] = entry_progress.emplace(lane_key(route[agent.route_pos], agent.lane), agent.progress);
                if (!inserted) it->second = std::min(it->second, agent.progress);
            }
        }

        for (auto& agent : agents) {
            if (!agent.active || agent.mode != Mode::Pedestrian) continue;
            const auto& route_template = templates[agent.route];
            const auto& route = route_template.edges;
            if (agent.tourist && agent.visit_until > time) {
                crowd.set_pref_velocity(agent.crowd_id, {0, 0});
                continue;
            }
            int edge_id = route[agent.route_pos];
            const NetworkEdge& edge = network.edge(edge_id);
            cm::Vec2 position = crowd.position(agent.crowd_id);
            cm::Vec2 target = network.node(edge.to).position;
            double distance = cm::norm(target - position);
            if (distance < 1.0) {
                if (network.node(edge.to).signal &&
                    !movement_green(network, edge_id, time, agent.mode, config.signal_plan)) {
                    crowd.set_pref_velocity(agent.crowd_id, {0, 0});
                    if (!agent.red_waiting) { ++result.metrics.red_stops; agent.red_waiting = true; }
                    continue;
                }
                agent.red_waiting = false;
                if (!agent.stop_edge_finished && begin_tourist_visit(agent, route_template, time)) {
                    finish_edge(agent, edge_id, time);
                    agent.stop_edge_finished = true;
                    crowd.set_pref_velocity(agent.crowd_id, {0, 0});
                    continue;
                }
                if (!agent.stop_edge_finished) finish_edge(agent, edge_id, time);
                agent.stop_edge_finished = false;
                ++agent.route_pos;
                if (agent.route_pos >= static_cast<int>(route.size())) {
                    agent.done = true; agent.active = false; agent.speed = 0;
                    agent.completion_time = time;
                    crowd.set_active(agent.crowd_id, false);
                    auto& counters = counters_for(result.metrics, agent);
                    counters.active = std::max(0, counters.active - 1);
                    ++counters.completed;
                    ++counters.removed;
                    if (agent.tourist) {
                        ++result.metrics.completed_tourists;
                        result.metrics.tourist_travel_seconds +=
                            std::max(0.0, time - agent.depart - agent.visit_seconds);
                        result.metrics.tourist_wait_seconds += agent.total_wait_seconds;
                    } else {
                        ++result.metrics.completed_pedestrians;
                    }
                    continue;
                }
                edge_id = route[agent.route_pos];
                target = network.node(network.edge(edge_id).to).position;
            }
            // Crowding on this physical segment lowers the preferred walking speed.
            const double crowd_factor = pedestrian_speed_factor(edge_id);
            // The factor caps ORCA's maximum speed too: in a dense counter-flow
            // ORCA may otherwise pick a fast sideways escape velocity and walk
            // through the crowd faster than the speed-density relation allows.
            crowd.set_max_speed(agent.crowd_id, agent.desired_speed * crowd_factor);
            cm::Vec2 preferred = cm::normalize(target - position) * (agent.desired_speed * crowd_factor);
            if (network.node(network.edge(edge_id).to).signal &&
                !movement_green(network, edge_id, time, agent.mode, config.signal_plan) && distance < 4.0) {
                preferred = {0, 0};
                if (!agent.red_waiting) { ++result.metrics.red_stops; agent.red_waiting = true; }
            } else {
                agent.red_waiting = false;
                result.metrics.pedestrian_crowd_slowdown_agent_seconds += (1.0 - crowd_factor) * config.dt;
            }
            crowd.set_pref_velocity(agent.crowd_id, preferred);
        }
        const auto crowd_start = stamp();
        crowd.step();
        add_time(crowd_start, result.metrics.crowd_seconds);
        for (auto& agent : agents)
            if (agent.active && agent.mode == Mode::Pedestrian)
                agent.speed = static_cast<float>(cm::norm(crowd.velocity(agent.crowd_id)));

        for (auto& agent : agents) {
            if (!agent.active || agent.speed >= 0.15f) continue;
            if (agent.tourist && agent.visit_until > time) continue;  // a planned visit is not traffic delay
            const int waiting_edge = templates[agent.route].edges[agent.route_pos];
            auto& waiting_stat = edge_stats[waiting_edge];
            waiting_stat.observed_wait_seconds[mode_slot(agent.mode)] += config.dt;
            waiting_stat.interval_wait_seconds[mode_slot(agent.mode)] += config.dt;
            // Signal attribution. A vehicle brakes to the stop line before it
            // ever reaches the transfer check, and vehicles behind it queue: any
            // stopped vehicle on an edge whose downstream signal is red for its
            // movement is waiting for that signal. Pedestrians are attributed
            // when they are held at the kerb (red_waiting). This splits the total
            // wait; it never adds to it.
            const bool signal_blocked = agent.mode == Mode::Pedestrian
                ? agent.red_waiting
                : agent.red_waiting ||
                  (network.node(network.edge(waiting_edge).to).signal &&
                   !movement_green(network, waiting_edge, time, agent.mode, config.signal_plan));
            if (signal_blocked) {
                waiting_stat.signal_delay_seconds += config.dt;
                waiting_stat.interval_signal_delay_seconds += config.dt;
                result.metrics.signal_delay_seconds += config.dt;
            }
            agent.edge_wait_seconds += config.dt;
            agent.total_wait_seconds += config.dt;
            result.metrics.total_wait_seconds += config.dt;
        }

        if (replay.is_open()) {
            for (const auto& a : agents) {
                if (!a.tourist || a.mode != Mode::Pedestrian ||
                    (!a.active && !(a.done && a.completion_time == time))) continue;
                const auto& route = templates[a.route].edges;
                const int edge_id = a.done ? route.back() : route[a.route_pos];
                const auto& edge = network.edge(edge_id);
                const auto& from = network.node(edge.from).position;
                const auto& to = network.node(edge.to).position;
                const auto position = a.done ? to : crowd.position(a.crowd_id);
                const double remaining_visit = std::max(0.0, a.visit_until - time - config.dt);
                const char* state = a.done ? "finished" : a.visit_until > time ? "visit" :
                    a.speed < 0.15f ? (a.red_waiting ? "red" : "waiting") : "walking";
                replay << (a.done ? time : time + config.dt) << ',' << a.id << ',' << position.x << ',' << position.y << ','
                       << edge_id << ',' << from.x << ',' << from.y << ',' << to.x << ',' << to.y << ','
                       << a.speed << ',' << segment_density(edge_id) << ',' << a.total_wait_seconds << ','
                       << a.visit_seconds - remaining_visit << ',' << state << ',' << a.attractions_visited
                       << ',' << a.depart << ',' << a.completion_time << '\n';
            }
        }

        order.clear();
        for (int i = 0; i < static_cast<int>(agents.size()); ++i)
            if (agents[i].active && agents[i].mode != Mode::Pedestrian) order.push_back(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            int ea = templates[agents[a].route].edges[agents[a].route_pos];
            int eb = templates[agents[b].route].edges[agents[b].route_pos];
            return std::tie(ea, agents[a].lane, agents[a].progress) <
                   std::tie(eb, agents[b].lane, agents[b].progress);
        });
        for (size_t k = order.size(); k > 1; --k) {
            int follower = order[k - 2], leader = order[k - 1];
            int ef = templates[agents[follower].route].edges[agents[follower].route_pos];
            int el = templates[agents[leader].route].edges[agents[leader].route_pos];
            if (ef != el || agents[follower].lane != agents[leader].lane) continue;
            float maximum = agents[leader].progress - agents[leader].radius -
                            agents[follower].radius - 0.25f;
            if (agents[follower].progress > maximum) {
                agents[follower].progress = std::max(0.0f, maximum);
                agents[follower].speed = std::min(agents[follower].speed, agents[leader].speed);
            }
        }
        for (size_t k = 1; k < order.size(); ++k) {
            int follower = order[k - 1], leader = order[k];
            int ef = templates[agents[follower].route].edges[agents[follower].route_pos];
            int el = templates[agents[leader].route].edges[agents[leader].route_pos];
            if (ef != el || agents[follower].lane != agents[leader].lane) continue;
            double gap = agents[leader].progress - agents[follower].progress -
                         agents[leader].radius - agents[follower].radius;
            result.metrics.min_vehicle_gap = std::min(result.metrics.min_vehicle_gap, gap);
            if (gap < -0.01) ++result.metrics.vehicle_overlaps;
        }
    }

    add_time(simulation_start, result.metrics.step_seconds);
    const auto normalize_start = stamp();
    for (auto& mode_delays : result.observed_delays)
        for (auto& item : mode_delays) item.second.mean_delay_seconds /= item.second.samples;
    for (auto& item : result.background_walking_delays)
        item.second.mean_delay_seconds /= item.second.samples;
    add_time(normalize_start, result.metrics.delay_seconds);

    if (replay.is_open()) {
        replay.close();
        if (!replay) throw std::runtime_error("cannot finish tourist replay");
    }
    for (const auto& agent : agents) {
        if (!agent.tourist) continue;
        TouristAgentRecord record;
        record.agent_id = agent.id;
        record.mode = agent.mode;
        record.attractions_total = templates[agent.route].attraction_count;
        record.attractions_visited = agent.attractions_visited;
        record.departure_seconds = agent.depart;
        record.completion_seconds = agent.completion_time;
        const double end_time = agent.done ? agent.completion_time : config.steps * config.dt;
        record.travel_seconds = agent.generated
            ? std::max(0.0, end_time - agent.depart - agent.visit_seconds) : 0;
        record.waiting_seconds = agent.total_wait_seconds;
        record.visit_seconds = agent.visit_seconds;
        record.generated = agent.generated;
        record.active = agent.active;
        record.completed = agent.done;
        const auto& route_edges = templates[agent.route].edges;
        for (int edge_id : route_edges) record.distance_total_m += network.edge(edge_id).length_m;
        if (agent.done) {
            record.distance_remaining_m = 0;
        } else if (!agent.active) {
            record.distance_remaining_m = record.distance_total_m;  // never entered the network
        } else {
            const int position = std::clamp(agent.route_pos, 0, static_cast<int>(route_edges.size()) - 1);
            const NetworkEdge& current = network.edge(route_edges[static_cast<size_t>(position)]);
            double left_on_edge = 0;
            if (agent.stop_edge_finished) {
                left_on_edge = 0;  // visiting the attraction at the end of this edge
            } else if (agent.mode == Mode::Pedestrian) {
                left_on_edge = cm::norm(network.node(current.to).position - crowd.position(agent.crowd_id));
            } else {
                left_on_edge = current.length_m - agent.progress;
            }
            record.distance_remaining_m = std::clamp(left_on_edge, 0.0, current.length_m);
            for (size_t k = static_cast<size_t>(position) + 1; k < route_edges.size(); ++k)
                record.distance_remaining_m += network.edge(route_edges[k]).length_m;
        }
        if (!agent.generated) {
            record.incomplete_reason = "not_generated_before_simulation_end";
        } else if (!agent.done && agent.attractions_visited == 0) {
            record.incomplete_reason = "simulation_ended_before_first_attraction";
            ++result.metrics.tourists_incomplete_at_end;
        } else if (!agent.done) {
            record.incomplete_reason = "simulation_ended_with_partial_itinerary";
            ++result.metrics.partial_tourists;
            ++result.metrics.tourists_incomplete_at_end;
        }
        result.tourist_records.push_back(std::move(record));
    }

    if (!config.tourist_metrics_path.empty() && !result.tourist_records.empty()) {
        const std::filesystem::path tourist_path(config.tourist_metrics_path);
        if (!tourist_path.parent_path().empty())
            std::filesystem::create_directories(tourist_path.parent_path());
        std::ofstream tourist_metrics(config.tourist_metrics_path);
        if (!tourist_metrics) throw std::runtime_error("cannot write " + config.tourist_metrics_path);
        tourist_metrics << "agent_id,mode,attractions_total,attractions_visited,current_destination_index,"
                           "departure_s,completion_s,travel_s,waiting_s,visit_s,generated,active,completed,"
                           "failed,incomplete_reason,distance_total_m,distance_remaining_m\n";
        for (const auto& record : result.tourist_records) {
            tourist_metrics << record.agent_id << ',' << mode_name(record.mode) << ','
                << record.attractions_total << ',' << record.attractions_visited << ','
                << std::min(record.attractions_visited, record.attractions_total) << ','
                << record.departure_seconds << ',' << record.completion_seconds << ','
                << record.travel_seconds << ',' << record.waiting_seconds << ','
                << record.visit_seconds << ',' << record.generated << ',' << record.active << ','
                << record.completed << ',' << record.failed << ',' << record.incomplete_reason << ','
                << record.distance_total_m << ',' << record.distance_remaining_m << '\n';
        }
    }

    for (int edge_id : config.closed_edges) edge_stats.try_emplace(edge_id);
    result.edge_observations.reserve(edge_stats.size());
    for (const auto& [edge_id, stat] : edge_stats) {
        if (edge_id < 0 || edge_id >= network.edge_count()) continue;
        const auto& edge = network.edge(edge_id);
        EdgeObservation observation;
        observation.edge_id = edge_id;
        observation.from = edge.from;
        observation.to = edge.to;
        observation.length_m = edge.length_m;
        observation.allowed_modes = edge.allowed_modes;
        observation.car_traversals = stat.traversals[0];
        observation.bicycle_traversals = stat.traversals[1];
        observation.pedestrian_traversals = stat.traversals[2];
        observation.completed_traversals = stat.traversals[0] + stat.traversals[1] + stat.traversals[2];
        observation.mean_traversal_seconds = observation.completed_traversals > 0
            ? stat.traversal_seconds / observation.completed_traversals : 0;
        observation.total_wait_seconds = stat.wait_seconds;
        observation.maximum_occupancy = stat.maximum_occupancy;
        observation.maximum_queue = stat.maximum_queue;
        observation.closed = config.closed_edges.count(edge_id) != 0;
        result.edge_observations.push_back(observation);
    }
    std::sort(result.edge_observations.begin(), result.edge_observations.end(),
              [](const EdgeObservation& a, const EdgeObservation& b) { return a.edge_id < b.edge_id; });

    if (!config.edge_metrics_path.empty()) {
        const std::filesystem::path metrics_path(config.edge_metrics_path);
        if (!metrics_path.parent_path().empty()) std::filesystem::create_directories(metrics_path.parent_path());
        std::ofstream metrics(config.edge_metrics_path);
        if (!metrics) throw std::runtime_error("cannot write " + config.edge_metrics_path);
        metrics << "edge_id,from,to,length_m,allowed_modes,traversals,cars,bicycles,pedestrians,"
                   "mean_traversal_s,total_wait_s,max_occupancy,max_queue,closed\n";
        for (const auto& item : result.edge_observations) {
            metrics << item.edge_id << ',' << item.from << ',' << item.to << ',' << item.length_m << ','
                    << static_cast<int>(item.allowed_modes) << ',' << item.completed_traversals << ','
                    << item.car_traversals << ',' << item.bicycle_traversals << ','
                    << item.pedestrian_traversals << ',' << item.mean_traversal_seconds << ','
                    << item.total_wait_seconds << ',' << item.maximum_occupancy << ','
                    << item.maximum_queue << ',' << item.closed << '\n';
        }
    }

    result.metrics.simulation_seconds = std::chrono::duration<double>(Clock::now() - simulation_start).count();
    result.simulated_seconds = config.steps * config.dt;
    if (!config.population_metrics_path.empty()) {
        const std::filesystem::path population_path(config.population_metrics_path);
        if (!population_path.parent_path().empty())
            std::filesystem::create_directories(population_path.parent_path());
        std::ofstream population(config.population_metrics_path);
        if (!population) throw std::runtime_error("cannot write " + config.population_metrics_path);
        population << "type,configured,generated,active,waiting_to_enter,peak_active,completed,removed\n";
        auto write_counts = [&](const char* name, const AgentCounters& c) {
            population << name << ',' << c.configured << ',' << c.generated << ',' << c.active << ','
                       << c.waiting_to_enter << ',' << c.peak_active << ',' << c.completed << ','
                       << c.removed << '\n';
        };
        write_counts("car", result.metrics.cars);
        write_counts("bicycle", result.metrics.bicycles);
        write_counts("pedestrian", result.metrics.pedestrians);
        write_counts("tourist", result.metrics.tourists);
    }
    if (log) {
        auto print_counts = [&](const char* name, const AgentCounters& counts) {
            *log << "  " << name << ": configured=" << counts.configured
                 << ", generated=" << counts.generated << ", active=" << counts.active
                 << ", waiting_to_enter=" << counts.waiting_to_enter
                 << ", peak_active=" << counts.peak_active << ", completed=" << counts.completed
                 << ", removed=" << counts.removed << '\n';
        };
        *log << "Belgrade network: " << result.nodes << " nodes, " << result.directed_edges
             << " directed edges, " << result.signals << " signals\n"
             << "Routes: " << templates.size() << " valid templates, " << result.metrics.invalid_routes
             << " failed attempts\n"
             << "Completed: cars=" << result.metrics.completed_cars << ", bicycles="
             << result.metrics.completed_bicycles << ", pedestrians=" << result.metrics.completed_pedestrians << '\n'
             << "Tourists completed=" << result.metrics.completed_tourists
             << ", partial=" << result.metrics.partial_tourists
             << ", incomplete_at_end=" << result.metrics.tourists_incomplete_at_end
             << ", failed=" << result.metrics.failed_tourists
             << ", attractions_visited=" << result.metrics.tourist_attractions_visited << '\n'
             << "Tourist itinerary: mean travel="
             << (result.metrics.completed_tourists > 0
                     ? result.metrics.tourist_travel_seconds / result.metrics.completed_tourists : 0)
             << " s, mean waiting="
             << (result.metrics.completed_tourists > 0
                     ? result.metrics.tourist_wait_seconds / result.metrics.completed_tourists : 0)
             << " s, mean leg travel="
             << (result.metrics.tourist_legs_completed > 0
                     ? result.metrics.tourist_leg_travel_seconds / result.metrics.tourist_legs_completed : 0)
             << " s\n"
             << "Population counters:\n";
        print_counts("cars", result.metrics.cars);
        print_counts("bicycles", result.metrics.bicycles);
        print_counts("pedestrians", result.metrics.pedestrians);
        print_counts("tourists", result.metrics.tourists);
        *log
             << "Safety: red violations=" << result.metrics.red_violations << ", vehicle overlaps="
             << result.metrics.vehicle_overlaps << ", min gap=" << result.metrics.min_vehicle_gap << " m\n"
             << "Traffic: red stops=" << result.metrics.red_stops << ", intersection transfers="
             << result.metrics.intersection_transfers << ", waiting="
             << result.metrics.total_wait_seconds << " agent-s, signal delay="
             << result.metrics.signal_delay_seconds << " agent-s\n"
             << "Pedestrian flow: model=" << (flow.enabled ? "weidmann" : "off")
             << ", crowd slowdown=" << result.metrics.pedestrian_crowd_slowdown_agent_seconds
             << " agent-s\n"
             << "Timing: load=" << result.metrics.load_seconds << " s, routes=" << result.metrics.route_seconds
             << " s, simulation=" << result.metrics.simulation_seconds << " s\n";
    }
    return result;
}

}  // namespace

CongestionProvenance read_congestion_provenance(const std::string& snapshots_path) {
    CongestionProvenance provenance;
    std::ifstream input(snapshots_path + ".meta");
    if (!input) return provenance;
    provenance.found = true;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = line.substr(0, equals), value = line.substr(equals + 1);
        try {
            if (key == "scenario") provenance.scenario = value;
            else if (key == "seed") provenance.seed = std::stoull(value);
            else if (key == "duration_s") provenance.duration_s = std::stod(value);
            else if (key == "dt") provenance.dt = std::stod(value);
            else if (key == "demand_multiplier") provenance.demand_multiplier = std::stod(value);
            else if (key == "format_version") provenance.format_version = value;
        } catch (const std::exception&) {
            throw std::runtime_error("malformed congestion provenance file: " + snapshots_path + ".meta");
        }
    }
    return provenance;
}

std::unordered_map<int, EdgeDelayObservation> load_congestion_delays(
    const std::string& path, Mode mode, double from_s, double to_s) {
    if (from_s > to_s) throw std::invalid_argument("congestion window start must not exceed its end");
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open congestion metrics: " + path);
    std::string line;
    if (!std::getline(input, line)) throw std::runtime_error("empty congestion metrics: " + path);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto header = split_csv(line);
    auto column = [&](const std::string& name) {
        auto found = std::find(header.begin(), header.end(), name);
        return found == header.end() ? -1 : static_cast<int>(found - header.begin());
    };
    const std::string prefix = mode == Mode::Car ? "car" : mode == Mode::Bicycle ? "bicycle" : "pedestrian";
    const int edge_col = column("edge_id");
    const int time_col = column("time_s");
    const int count_col = column(prefix + "_traversals");
    const int delay_col = column(prefix + "_delay_s");
    if (edge_col < 0 || count_col < 0 || delay_col < 0)
        throw std::runtime_error("congestion metrics lack edge_id/" + prefix + "_traversals/" + prefix +
                                 "_delay_s columns (regenerate congestion_snapshots.csv with this version): " + path);
    struct Sum { double delay = 0; int samples = 0; };
    std::unordered_map<int, Sum> sums;
    const int needed = std::max({edge_col, time_col, count_col, delay_col});
    double previous_time = -std::numeric_limits<double>::infinity();
    std::vector<std::pair<const char*, const char*>> cells;
    // from_chars needs neither the locale nor a temporary string per cell.
    const auto number = [&](int index, auto& value) {
        const auto [begin, end] = cells[static_cast<size_t>(index)];
        const auto parsed = std::from_chars(begin, end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
            throw std::runtime_error("congestion metrics contain an invalid number: " + path);
    };
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        cells.clear();
        const char* begin = line.data();
        const char* const line_end = begin + line.size();
        for (const char* p = begin; p != line_end; ++p)
            if (*p == ',') { cells.push_back({begin, p}); begin = p + 1; }
        cells.push_back({begin, line_end});
        if (static_cast<int>(cells.size()) <= needed) continue;
        if (time_col >= 0) {
            double t = 0;
            number(time_col, t);
            if (!std::isfinite(t) || t < previous_time)
                throw std::runtime_error("congestion metrics timestamps must be finite and nondecreasing: " + path);
            previous_time = t;
            if (t < from_s || t > to_s) continue;
        }
        int samples = 0, edge_id = 0;
        double delay = 0;
        number(count_col, samples);
        number(delay_col, delay);
        number(edge_col, edge_id);
        if (!std::isfinite(delay))
            throw std::runtime_error("congestion metrics contain an invalid delay: " + path);
        if (samples <= 0) continue;
        auto& sum = sums[edge_id];
        // A traversal can be slightly faster than the nominal free-flow speed
        // (for example a test pedestrian with a 2 m/s desired speed). Such a
        // sample means zero congestion delay, never a routing bonus.
        sum.delay += samples * std::max(0.0, delay);
        sum.samples += samples;
    }
    std::unordered_map<int, EdgeDelayObservation> result;
    result.reserve(sums.size());
    for (const auto& [edge_id, sum] : sums)
        result[edge_id] = {sum.delay / sum.samples, sum.samples};
    return result;
}

}  // namespace bg
