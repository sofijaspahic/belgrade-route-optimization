#include "city.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numeric>
#include <queue>
#include <sstream>
#include <stdexcept>

namespace cm {

namespace {
using Clock = std::chrono::steady_clock;

double parse_clock(const std::string& s) {   // "10:30" -> seconds since midnight
    auto c = s.find(':');
    if (c == std::string::npos) throw std::runtime_error("bad time: " + s);
    return std::stoi(s.substr(0, c)) * 3600.0 + std::stoi(s.substr(c + 1)) * 60.0;
}

std::vector<std::vector<std::string>> read_csv(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open " + path + " (run src/prepare_data.py first)");
    std::vector<std::vector<std::string>> rows;
    std::string line;
    std::getline(f, line);   // header
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> cells;
        std::stringstream ss(line);
        std::string c;
        while (std::getline(ss, c, ',')) cells.push_back(c);
        if (!line.empty() && line.back() == ',') cells.emplace_back();
        rows.push_back(cells);
    }
    return rows;
}
}  // namespace

double weidmann_rel_speed(double rho) {
    const double gamma = 1.913, rho_max = 5.4;
    if (rho <= 1e-6) return 1.0;
    rho = std::min(rho, rho_max - 1e-6);
    return std::max(0.0, 1.0 - std::exp(-gamma * (1.0 / rho - 1.0 / rho_max)));
}

bool intersection_pedestrian_green(double time_s) {
    const double phase = std::fmod(time_s, 56.0);
    return phase >= 38.0 && phase < 51.0;
}

// ---------------------------------------------------------------- StreetGraph
void StreetGraph::load(const std::string& dir, const Projection& proj) {
    auto nodes = read_csv(dir + "/nodes.csv");
    pos_.assign(nodes.size(), {});
    lo_ = {1e18, 1e18};
    hi_ = {-1e18, -1e18};
    for (const auto& r : nodes) {
        int id = std::stoi(r[0]);
        pos_.at(id) = proj.to_xy(std::stod(r[1]), std::stod(r[2]));
        lo_ = {std::min(lo_.x, pos_[id].x), std::min(lo_.y, pos_[id].y)};
        hi_ = {std::max(hi_.x, pos_[id].x), std::max(hi_.y, pos_[id].y)};
    }
    edges_.clear();
    for (const auto& r : read_csv(dir + "/edges.csv")) {
        Edge e;
        e.u = std::stoi(r[0]);
        e.v = std::stoi(r[1]);
        e.length = std::stod(r[2]);
        e.width = std::stod(r[3]);
        e.highway = r.size() > 4 ? r[4] : "";
        e.name = r.size() > 5 ? r[5] : "";
        edges_.push_back(e);
    }
    // CSR adjacency (undirected: pedestrians may walk both ways)
    start_.assign(pos_.size() + 1, 0);
    for (const auto& e : edges_) { ++start_[e.u + 1]; ++start_[e.v + 1]; }
    for (size_t i = 0; i < pos_.size(); ++i) start_[i + 1] += start_[i];
    adj_.assign(start_.back(), {0, 0});
    std::vector<int> fill(start_.begin(), start_.end() - 1);
    for (int k = 0; k < static_cast<int>(edges_.size()); ++k) {
        adj_[fill[edges_[k].u]++] = {edges_[k].v, k};
        adj_[fill[edges_[k].v]++] = {edges_[k].u, k};
    }
}

int StreetGraph::nearest_node(const Vec2& p) const {
    int best = -1;
    double bd = std::numeric_limits<double>::infinity();
    for (int i = 0; i < size(); ++i) {
        double d = abs_sq(pos_[i] - p);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

// ---------------------------------------------------------------- Router
void Router::compute(const StreetGraph& g, const std::vector<double>& edge_cost, const std::vector<int>& targets) {
    auto t0 = Clock::now();
    n_ = static_cast<size_t>(g.size());
    targets_ = targets;
    next_.assign(targets.size() * n_, -1);
    next_edge_.assign(targets.size() * n_, -1);
    cost_.assign(targets.size() * n_, std::numeric_limits<float>::infinity());
    const auto& st = g.adj_start();
    const auto& adj = g.adj();
    // Dijkstra FROM each target over the undirected graph gives, for every node, the
    // neighbor that is one step closer to the target: exactly the "next hop".
#pragma omp parallel for schedule(dynamic, 1)
    for (int t = 0; t < static_cast<int>(targets.size()); ++t) {
        float* dist = &cost_[t * n_];
        int* next = &next_[t * n_];
        int* next_e = &next_edge_[t * n_];
        using QE = std::pair<double, int>;
        std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
        dist[targets[t]] = 0;
        next[targets[t]] = targets[t];
        pq.push({0, targets[t]});
        while (!pq.empty()) {
            auto [d, u] = pq.top();
            pq.pop();
            if (static_cast<float>(d) > dist[u]) continue;
            for (int k = st[u]; k < st[u + 1]; ++k) {
                auto [v, e] = adj[k];
                double nd = d + edge_cost[e];
                if (nd < dist[v]) {
                    dist[v] = static_cast<float>(nd);
                    next[v] = u;        // from v, walk to u (towards the target)
                    next_e[v] = e;
                    pq.push({nd, v});
                }
            }
        }
    }
    last_ms_ = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

// ---------------------------------------------------------------- CitySim
CitySim::CitySim(const YamlNode& cfg, const std::string& root)
    : crowd_(CrowdParams{}) {
    const YamlNode& c = cfg["crowd"];
    cp_.dt = c["dt"].num(0.25);
    cp_.neighbor_dist = c["neighbor_dist"].num(3.0);
    cp_.max_neighbors = c["max_neighbors"].integer(10);
    cp_.time_horizon = c["time_horizon"].num(2.0);
    cp_.time_horizon_obst = c["time_horizon_obst"].num(1.0);
    crowd_ = CrowdSim(cp_);

    const YamlNode& s = cfg["sim"];
    t0_clock_ = parse_clock(s["start"].str("10:00"));
    t_end_ = parse_clock(s["end"].str("12:00")) - t0_clock_;
    rng_.seed(static_cast<uint64_t>(s["seed"].integer(1)));
    routing_ = cfg["routing"]["mode"].str("shortest");
    reroute_every_s_ = cfg["routing"]["update_every_s"].num(60);
    free_speed_ = cfg["routing"]["free_speed"].num(1.3);
    density_smoothing_ = cfg["routing"]["density_smoothing"].num(0.5);
    density_every_s_ = cfg["routing"]["density_every_s"].num(10);
    crowd_penalty_ = cfg["routing"]["crowd_penalty"].num(0);
    metrics_every_s_ = s["metrics_every_s"].num(60);
    traj_every_s_ = s["trajectory_every_s"].num(0);

    const YamlNode& a = cfg["agents"];
    tourist_rate_ = a["tourists_per_min"].num(20);
    local_rate_ = a["locals_per_min"].num(30);
    wish_min_ = a["wishes"][0].integer(2);
    wish_max_ = a["wishes"][1].integer(4);
    tourist_speed_ = a["tourist_speed"].num(1.1);
    local_speed_ = a["local_speed"].num(1.35);
    speed_sd_ = a["speed_sd"].num(0.2);
    radius_ = a["radius"].num(0.25);
    visit_stretch_ = a["visit_stretch"].num(0.35);
    arrive_radius_ = a["arrive_radius"].num(2.0);
    max_trip_m_ = a["max_trip_km"].num(4.0) * 1000.0;

    const YamlNode& control = cfg["controlled_intersection"];
    intersection_control_ = control["enabled"].boolean(false);
    if (intersection_control_) {
        intersection_center_ = proj_.to_xy(control["lat"].num(44.8083693),
                                           control["lon"].num(20.463491));
        intersection_hold_radius_ = control["hold_radius_m"].num(18.0);
        intersection_clear_radius_ = control["clear_radius_m"].num(5.0);
    }

    std::string data = root + "/" + cfg["data"]["processed"].str("data/processed");
    graph_.load(data, proj_);

    for (const auto& r : read_csv(root + "/" + cfg["data"]["pois"].str("data/raw/pois.csv"))) {
        Poi p;
        p.id = r[0];
        p.name = r[1];
        p.p = proj_.to_xy(std::stod(r[2]), std::stod(r[3]));
        p.visit_min = std::stod(r[4]);
        p.capacity = std::stod(r[5]);
        p.popularity = std::stod(r[6]);
        p.node = graph_.nearest_node(p.p);
        pois_.push_back(p);
    }
    const YamlNode& ent = cfg["entries"];
    for (size_t i = 0; i < ent.size(); ++i) {
        Entry e;
        e.name = ent[i]["name"].str("entry");
        e.p = proj_.to_xy(ent[i]["lat"].num(0), ent[i]["lon"].num(0));
        e.weight = ent[i]["weight"].num(1);
        e.node = graph_.nearest_node(e.p);
        entries_.push_back(e);
    }
    if (pois_.empty() || entries_.empty()) throw std::runtime_error("config needs POIs and entries");

    // router targets: [0, P) = POIs, [P, P+E) = entries
    std::vector<int> targets;
    for (const auto& p : pois_) targets.push_back(p.node);
    for (const auto& e : entries_) targets.push_back(e.node);
    length_cost_.resize(graph_.edges().size());
    for (size_t k = 0; k < graph_.edges().size(); ++k) length_cost_[k] = graph_.edges()[k].length;
    len_router_.compute(graph_, length_cost_, targets);
    edge_cost_ = length_cost_;
    router_ = len_router_;
    density_.assign(graph_.edges().size(), 0.0);
    edge_count_.assign(graph_.edges().size(), 0);
    next_reroute_ = reroute_every_s_;

    if (traj_every_s_ > 0) {
        std::string out = root + "/" + cfg["output"]["dir"].str("results/outputs/run");
        std::filesystem::create_directories(out);
        traj_path_ = out + "/trajectories.csv";
        std::ofstream(traj_path_) << "t,agent,kind,x,y,ped_green\n";
    }
}

void CitySim::spawn(double dt) {
    std::poisson_distribution<int> nt(tourist_rate_ * dt / 60.0), nl(local_rate_ * dt / 60.0);
    for (int k = nt(rng_); k > 0; --k) spawn_agent(Kind::Tourist);
    for (int k = nl(rng_); k > 0; --k) spawn_agent(Kind::Local);
}

void CitySim::spawn_agent(Kind kind) {
    const int P = static_cast<int>(pois_.size()), E = static_cast<int>(entries_.size());
    std::vector<double> ew;
    for (const auto& e : entries_) ew.push_back(e.weight);
    int origin = std::discrete_distribution<int>(ew.begin(), ew.end())(rng_);

    Agent a;
    a.kind = kind;
    a.t_spawn = t_;
    a.cur_node = entries_[origin].node;
    std::normal_distribution<double> sp(kind == Kind::Tourist ? tourist_speed_ : local_speed_, speed_sd_);
    a.pref_speed = std::clamp(sp(rng_), 0.5, 2.0);

    if (kind == Kind::Tourist) {
        // pick k attractions weighted by popularity, then order them greedily by distance
        int k = std::uniform_int_distribution<int>(wish_min_, wish_max_)(rng_);
        // only attractions within walking range of the origin (on a city-wide graph,
        // nobody walks from Zemun to Slavija); weighted by popularity
        std::vector<double> w;
        int reachable = 0;
        for (int j = 0; j < P; ++j) {
            bool near = len_router_.cost(j, a.cur_node) <= max_trip_m_;
            w.push_back(near ? pois_[j].popularity : 0.0);
            reachable += near;
        }
        std::vector<int> wishes;
        for (int j = 0; j < k && j < reachable; ++j) {
            int idx = std::discrete_distribution<int>(w.begin(), w.end())(rng_);
            wishes.push_back(idx);
            w[idx] = 0;
        }
        int at = a.cur_node;
        while (!wishes.empty()) {
            auto best = std::min_element(wishes.begin(), wishes.end(), [&](int x, int y) {
                return len_router_.cost(x, at) < len_router_.cost(y, at);
            });
            a.plan.push_back(*best);
            at = pois_[*best].node;
            wishes.erase(best);
        }
        a.plan.push_back(P + origin);   // back to where they came from
    } else {
        int dest = origin;
        if (E > 1)
            while (dest == origin) dest = std::uniform_int_distribution<int>(0, E - 1)(rng_);
        a.plan.push_back(P + dest);
    }

    std::uniform_real_distribution<double> jitter(-1.5, 1.5);
    Vec2 p = graph_.node(a.cur_node) + Vec2{jitter(rng_), jitter(rng_)};
    a.id = crowd_.add_agent(p, radius_, 2.0);
    crowd_to_agent_.push_back(static_cast<int>(agents_.size()));
    agents_.push_back(a);
    start_leg(agents_.back());
}

void CitySim::start_leg(Agent& a) {
    int target = a.plan[a.plan_pos];
    a.shortest_m += len_router_.cost(target, a.cur_node);
    a.freeflow_s += len_router_.cost(target, a.cur_node) / a.pref_speed;
    a.next_node = router_.next_node(target, a.cur_node);
    a.cur_edge = router_.next_edge(target, a.cur_node);
    a.state = State::Walking;
    crowd_.set_active(a.id, true);
}

void CitySim::update_agent(Agent& a) {
    const int P = static_cast<int>(pois_.size());
    if (a.state == State::Visiting) {
        if (t_ < a.visit_end) return;
        Poi& p = pois_[a.plan[a.plan_pos]];
        --p.inside;
        std::uniform_real_distribution<double> jitter(-1.5, 1.5);
        crowd_.set_position(a.id, graph_.node(p.node) + Vec2{jitter(rng_), jitter(rng_)});
        crowd_.set_velocity(a.id, {0, 0});
        ++a.plan_pos;
        start_leg(a);
        return;
    }
    if (a.state != State::Walking) return;

    a.walk_s += cp_.dt;
    a.dist_m += norm(crowd_.velocity(a.id)) * cp_.dt;
    const int target = a.plan[a.plan_pos];
    const int target_node = router_.target_node(target);
    const Vec2 pos = crowd_.position(a.id);

    // advance along the route when the next node is reached (or already passed)
    for (int guard = 0; guard < 4 && a.cur_node != target_node; ++guard) {
        Vec2 wp = graph_.node(a.next_node);
        Vec2 seg = wp - graph_.node(a.cur_node);
        bool reached = abs_sq(wp - pos) < arrive_radius_ * arrive_radius_;
        bool passed = abs_sq(seg) > 1e-9 && dot(pos - wp, seg) > 0;
        if (!(reached || passed)) break;
        a.cur_node = a.next_node;
        if (a.cur_node == target_node) break;
        a.next_node = router_.next_node(target, a.cur_node);
        a.cur_edge = router_.next_edge(target, a.cur_node);
    }

    if (a.cur_node == target_node) {   // arrived at the goal of this leg
        crowd_.set_active(a.id, false);
        crowd_.set_velocity(a.id, {0, 0});
        a.cur_edge = -1;
        if (target < P) {                // an attraction: visit it
            Poi& p = pois_[target];
            ++p.inside;
            ++p.visits;
            double x = p.inside / p.capacity;
            p.peak_ratio = std::max(p.peak_ratio, x);
            a.visit_end = t_ + 60.0 * p.visit_min * (1.0 + visit_stretch_ * x * x);
            a.state = State::Visiting;
        } else {                         // an exit: done
            a.state = State::Done;
            a.t_done = t_;
        }
        return;
    }
    Vec2 to = graph_.node(a.next_node) - pos;
    if (intersection_control_ && !pedestrian_green()) {
        const double distance = norm(pos - intersection_center_);
        const double next_distance = norm(graph_.node(a.next_node) - intersection_center_);
        const bool approaching = next_distance + 0.25 < distance;
        const bool waiting_zone = distance <= intersection_hold_radius_ &&
                                  distance > intersection_clear_radius_;
        if (approaching && waiting_zone) {
            crowd_.set_pref_velocity(a.id, {0, 0});
            return;
        }
    }
    crowd_.set_pref_velocity(a.id, normalize(to) * a.pref_speed);
}

bool CitySim::pedestrian_green() const {
    return !intersection_control_ || intersection_pedestrian_green(t_);
}

void CitySim::update_density() {
    std::fill(edge_count_.begin(), edge_count_.end(), 0);
    for (const auto& a : agents_)
        if (a.state == State::Walking && a.cur_edge >= 0) ++edge_count_[a.cur_edge];
    const auto& E = graph_.edges();
#pragma omp parallel for schedule(static)
    for (int k = 0; k < static_cast<int>(E.size()); ++k) {
        // short OSM segments make densities noisy: use at least 10 m of street, and smooth over time
        double rho = edge_count_[k] / (std::max(E[k].length, 10.0) * E[k].width);
        density_[k] += density_smoothing_ * (rho - density_[k]);
    }
}

void CitySim::reroute() {
    if (routing_ != "crowd_aware") return;
    const auto& E = graph_.edges();
    // travel time at the current density (Weidmann), optionally times a discomfort factor:
    //   cost = length / (v0 * v_rel(rho)) * (1 + crowd_penalty * rho)
    for (size_t k = 0; k < E.size(); ++k)
        edge_cost_[k] = E[k].length / (free_speed_ * std::max(min_rel_speed_, weidmann_rel_speed(density_[k]))) *
                        (1.0 + crowd_penalty_ * density_[k]);
    std::vector<int> targets;
    for (const auto& p : pois_) targets.push_back(p.node);
    for (const auto& e : entries_) targets.push_back(e.node);
    // Walking agents keep their current next node; from there on they follow the new tree.
    router_.compute(graph_, edge_cost_, targets);
}

void CitySim::record_snapshot() {
    Snapshot s;
    s.t = t_;
    double sum_v = 0, sum_ratio = 0;
    for (const auto& a : agents_) {
        if (a.state == State::Walking) {
            ++s.walking;
            double v = norm(crowd_.velocity(a.id));
            sum_v += v;
            sum_ratio += v / a.pref_speed;
        } else if (a.state == State::Visiting) ++s.visiting;
        else ++s.done;
    }
    s.mean_speed = s.walking ? sum_v / s.walking : 0;
    s.speed_ratio = s.walking ? sum_ratio / s.walking : 0;
    double sum_d = 0;
    int occupied = 0;
    for (size_t k = 0; k < density_.size(); ++k) {
        if (edge_count_[k] > 0) { sum_d += density_[k]; ++occupied; }
        if (density_[k] > s.max_density) {
            s.max_density = density_[k];
            s.busiest_street = graph_.edges()[k].name.empty() ? graph_.edges()[k].highway : graph_.edges()[k].name;
        }
    }
    s.mean_density = occupied ? sum_d / occupied : 0;
    s.step_ms = steps_ ? step_ms_sum_ / steps_ : 0;
    s.route_ms = router_.last_ms();
    series_.push_back(s);
}

void CitySim::step() {
    auto t0 = Clock::now();
    spawn(cp_.dt);
    for (auto& a : agents_) update_agent(a);
    crowd_.step();
    t_ += cp_.dt;
    // densities over all streets are O(#edges): measure every density_every_s, not every step
    if (t_ >= next_density_) { update_density(); next_density_ += density_every_s_; }
    if (t_ >= next_reroute_) { reroute(); next_reroute_ += reroute_every_s_; }
    step_ms_sum_ += std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    ++steps_;
    if (t_ >= next_metrics_) { record_snapshot(); next_metrics_ += metrics_every_s_; }
    if (!traj_path_.empty() && std::fmod(t_, traj_every_s_) < cp_.dt) {
        std::ofstream f(traj_path_, std::ios::app);
        for (const auto& a : agents_)
            if (a.state == State::Walking)
                f << t_ << ',' << a.id << ',' << (a.kind == Kind::Tourist ? 'T' : 'L') << ','
                  << crowd_.position(a.id).x << ',' << crowd_.position(a.id).y << ','
                  << (pedestrian_green() ? 1 : 0) << '\n';
    }
}

Summary CitySim::summary() const {
    Summary s;
    std::vector<double> delays;
    double trip = 0, ratio = 0, detour = 0;
    int ratio_n = 0;
    for (const auto& a : agents_) {
        ++s.spawned;
        if (a.walk_s > 0) { ratio += a.dist_m / a.walk_s / a.pref_speed; ++ratio_n; }
        if (a.state != State::Done) continue;
        ++s.finished;
        delays.push_back(a.crowd_delay_s());
        detour += a.detour_m();
        trip += (a.t_done - a.t_spawn) / 60.0;
    }
    if (s.finished) s.mean_detour_m = detour / s.finished;
    if (!delays.empty()) {
        std::sort(delays.begin(), delays.end());
        s.mean_delay_s = std::accumulate(delays.begin(), delays.end(), 0.0) / delays.size();
        s.p95_delay_s = delays[std::min(delays.size() - 1, static_cast<size_t>(0.95 * delays.size()))];
        s.mean_trip_min = trip / s.finished;
    }
    s.mean_speed_ratio = ratio_n ? ratio / ratio_n : 0;
    for (const auto& snap : series_)
        if (snap.max_density > s.max_density) { s.max_density = snap.max_density; s.busiest_street = snap.busiest_street; }
    s.mean_step_ms = steps_ ? step_ms_sum_ / steps_ : 0;
    return s;
}

void CitySim::write_outputs(const std::string& dir) const {
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir + "/timeseries.csv");
        f << "t_s,walking,visiting,done,mean_speed,speed_ratio,max_density,mean_density,busiest_street,step_ms,"
             "route_ms\n";
        for (const auto& s : series_)
            f << s.t << ',' << s.walking << ',' << s.visiting << ',' << s.done << ',' << s.mean_speed << ','
              << s.speed_ratio << ',' << s.max_density << ',' << s.mean_density << ',' << s.busiest_street << ','
              << s.step_ms << ',' << s.route_ms << '\n';
    }
    {
        std::ofstream f(dir + "/agents.csv");
        f << "agent,kind,state,t_spawn,t_done,walk_s,dist_m,shortest_m,crowd_delay_s,detour_m,pref_speed,stops\n";
        for (const auto& a : agents_)
            f << a.id << ',' << (a.kind == Kind::Tourist ? "tourist" : "local") << ','
              << (a.state == State::Done ? "done" : a.state == State::Visiting ? "visiting" : "walking") << ','
              << a.t_spawn << ',' << a.t_done << ',' << a.walk_s << ',' << a.dist_m << ',' << a.shortest_m << ','
              << a.crowd_delay_s() << ',' << a.detour_m() << ',' << a.pref_speed << ',' << a.plan.size() << '\n';
    }
    {
        std::ofstream f(dir + "/pois.csv");
        f << "poi,visits,peak_ratio\n";
        for (const auto& p : pois_) f << p.id << ',' << p.visits << ',' << p.peak_ratio << '\n';
    }
}

}  // namespace cm
