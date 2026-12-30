#include "validation.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>

#ifdef WITH_RVO2
#include <RVO.h>
#endif

namespace cm {

CrowdParams read_crowd_params(const YamlNode& c) {
    CrowdParams p;
    p.dt = c["dt"].num(p.dt);
    p.neighbor_dist = c["neighbor_dist"].num(p.neighbor_dist);
    p.max_neighbors = c["max_neighbors"].integer(p.max_neighbors);
    p.time_horizon = c["time_horizon"].num(p.time_horizon);
    p.time_horizon_obst = c["time_horizon_obst"].num(p.time_horizon_obst);
    p.brute_force = c["brute_force"].boolean(false);
    return p;
}

// ---------------------------------------------------------------- engines
namespace {

class OwnEngine : public Engine {
public:
    explicit OwnEngine(const CrowdParams& p) : sim_(p) {}
    const char* name() const override { return "own_orca"; }
    int add_agent(const Vec2& p, double r, double v) override { return sim_.add_agent(p, r, v); }
    void add_wall(const Vec2& a, const Vec2& b) override { sim_.add_wall(a, b); }
    void set_pref_velocity(int i, const Vec2& v) override { sim_.set_pref_velocity(i, v); }
    void set_position(int i, const Vec2& p) override { sim_.set_position(i, p); }
    void step() override { sim_.step(); }
    Vec2 position(int i) const override { return sim_.position(i); }
    Vec2 velocity(int i) const override { return sim_.velocity(i); }
    int size() const override { return sim_.size(); }
private:
    CrowdSim sim_;
};

#ifdef WITH_RVO2
class Rvo2Engine : public Engine {
public:
    explicit Rvo2Engine(const CrowdParams& p) : p_(p) { sim_.setTimeStep(static_cast<float>(p.dt)); }
    const char* name() const override { return "rvo2"; }
    int add_agent(const Vec2& p, double r, double v) override {
        return static_cast<int>(sim_.addAgent(RVO::Vector2(static_cast<float>(p.x), static_cast<float>(p.y)),
                                              static_cast<float>(p_.neighbor_dist),
                                              static_cast<std::size_t>(p_.max_neighbors),
                                              static_cast<float>(p_.time_horizon),
                                              static_cast<float>(p_.time_horizon_obst), static_cast<float>(r),
                                              static_cast<float>(v)));
    }
    void add_wall(const Vec2& a, const Vec2& b) override {
        // a thin rectangle around the segment (RVO2 obstacles are polygons, counter-clockwise)
        Vec2 d = normalize(b - a), n{-d.y, d.x};
        const double t = 0.05;
        std::vector<RVO::Vector2> poly;
        for (Vec2 q : {a - n * t, b - n * t, b + n * t, a + n * t})
            poly.emplace_back(static_cast<float>(q.x), static_cast<float>(q.y));
        sim_.addObstacle(poly);
    }
    void finalize() override { sim_.processObstacles(); }
    void set_pref_velocity(int i, const Vec2& v) override {
        sim_.setAgentPrefVelocity(i, RVO::Vector2(static_cast<float>(v.x), static_cast<float>(v.y)));
    }
    void set_position(int i, const Vec2& p) override {
        sim_.setAgentPosition(i, RVO::Vector2(static_cast<float>(p.x), static_cast<float>(p.y)));
    }
    void step() override { sim_.doStep(); }
    Vec2 position(int i) const override {
        auto q = sim_.getAgentPosition(i);
        return {q.x(), q.y()};
    }
    Vec2 velocity(int i) const override {
        auto q = sim_.getAgentVelocity(i);
        return {q.x(), q.y()};
    }
    int size() const override { return static_cast<int>(sim_.getNumAgents()); }
private:
    CrowdParams p_;
    RVO::RVOSimulator sim_;
};
#endif

double now_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace

std::unique_ptr<Engine> make_own_engine(const CrowdParams& p) { return std::make_unique<OwnEngine>(p); }

std::unique_ptr<Engine> make_rvo2_engine(const CrowdParams& p) {
#ifdef WITH_RVO2
    return std::make_unique<Rvo2Engine>(p);
#else
    (void)p;
    return nullptr;
#endif
}

bool rvo2_available() {
#ifdef WITH_RVO2
    return true;
#else
    return false;
#endif
}

// ---------------------------------------------------------------- circle
CircleResult run_circle(Engine& e, const YamlNode& cfg, const CrowdParams& p, int jitter_seed) {
    const int n = cfg["agents"].integer(250);
    const double R = cfg["circle_radius"].num(200);
    const double r = cfg["agent_radius"].num(1.5);
    const double vmax = cfg["max_speed"].num(2.0);
    const double goal_tol = cfg["goal_tolerance"].num(1.0);
    const double t_max = cfg["max_time"].num(2000);

    std::vector<Vec2> goal;
    std::mt19937_64 jrng(static_cast<uint64_t>(jitter_seed));
    std::uniform_real_distribution<double> J(-cfg["jitter_m"].num(0.1), cfg["jitter_m"].num(0.1));
    for (int i = 0; i < n; ++i) {
        double a = 2 * pi * i / n;
        Vec2 pos{R * std::cos(a), R * std::sin(a)};
        goal.push_back(-pos);
        if (jitter_seed > 0) pos += Vec2{J(jrng), J(jrng)};
        e.add_agent(pos, r, vmax);
    }
    e.finalize();

    CircleResult res;
    res.engine = e.name();
    res.min_distance = 1e18;
    std::vector<double> arrival(n, -1);
    long overlap = 0, samples = 0;
    double t = 0, step_ms = 0;
    int steps = 0;
    while (t < t_max) {
        int left = 0;
        for (int i = 0; i < n; ++i) {
            Vec2 g = goal[i] - e.position(i);
            if (abs_sq(g) <= goal_tol * goal_tol) {
                if (arrival[i] < 0) arrival[i] = t;
                e.set_pref_velocity(i, {0, 0});
            } else {
                ++left;
                e.set_pref_velocity(i, abs_sq(g) > vmax * vmax ? normalize(g) * vmax : g);
            }
        }
        if (left == 0) { res.finished = true; break; }
        double t0 = now_ms();
        e.step();
        step_ms += now_ms() - t0;
        ++steps;
        t += p.dt;
        // pairwise distances (only pairs that are close; O(n^2) is fine for a few hundred agents)
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j) {
                double d = norm(e.position(i) - e.position(j));
                if (d < 4 * r) {
                    ++samples;
                    if (d < 2 * r * 0.999) ++overlap;
                    res.min_distance = std::min(res.min_distance, d);
                }
            }
    }
    double sum = 0;
    int cnt = 0;
    for (double a : arrival)
        if (a >= 0) { sum += a; ++cnt; }
    res.completion_s = t;
    res.mean_arrival_s = cnt ? sum / cnt : 0;
    res.overlap_ratio = samples ? static_cast<double>(overlap) / samples : 0;
    res.ms_per_step = steps ? step_ms / steps : 0;
    return res;
}

Agreement lockstep_agreement(const CrowdParams& p, int n, double steps, double tol) {
    Agreement ag;
    ag.agents = n;
    auto a = make_own_engine(p), b = make_rvo2_engine(p);
    if (!b) return ag;
    std::vector<Vec2> goal;
    for (int i = 0; i < n; ++i) {
        double ang = 2 * pi * i / n;
        Vec2 pos{200 * std::cos(ang), 200 * std::sin(ang)};
        a->add_agent(pos, 1.5, 2.0);
        b->add_agent(pos, 1.5, 2.0);
        goal.push_back(-pos);
    }
    a->finalize();
    b->finalize();
    for (int s = 0; s < static_cast<int>(steps); ++s) {
        for (int i = 0; i < n; ++i)
            for (Engine* e : {a.get(), b.get()}) {
                Vec2 g = goal[i] - e->position(i);
                e->set_pref_velocity(i, abs_sq(g) > 4.0 ? normalize(g) * 2.0 : g);
            }
        a->step();
        b->step();
        double md = 0;
        for (int i = 0; i < n; ++i) md = std::max(md, norm(a->position(i) - b->position(i)));
        ag.max_diff = std::max(ag.max_diff, md);
        if (md > tol && ag.first_divergence_step < 0) ag.first_divergence_step = s;
        ag.steps = s + 1;
    }
    return ag;
}

// ---------------------------------------------------------------- corridor
std::vector<CorridorRow> run_corridor(bool use_rvo2, const YamlNode& cfg, const CrowdParams& p) {
    const double L = cfg["length"].num(60), W = cfg["width"].num(8);
    const double bidir = cfg["opposite_share"].num(0.5);
    const double r = cfg["agent_radius"].num(0.25);
    const double v_mean = cfg["speed_mean"].num(1.25), v_sd = cfg["speed_sd"].num(0.2);
    const double warmup = cfg["warmup_s"].num(20), measure = cfg["measure_s"].num(40);
    const int seed = cfg["seed"].integer(1);
    std::vector<CorridorRow> out;

    for (double dens : cfg["densities"].nums()) {
        auto e = use_rvo2 ? make_rvo2_engine(p) : make_own_engine(p);
        if (!e) return out;
        std::mt19937_64 rng(static_cast<uint64_t>(seed) * 1000 + static_cast<uint64_t>(dens * 100));
        std::uniform_real_distribution<double> U(0, 1);
        std::normal_distribution<double> speed(v_mean, v_sd);
        // same initial state for both engines: non-overlapping random placement
        int n_target = static_cast<int>(std::lround(dens * L * W));
        std::vector<Vec2> pos;
        std::vector<double> dir, vpref;
        int attempts = 0;
        while (static_cast<int>(pos.size()) < n_target && attempts++ < 2000000) {
            Vec2 c{U(rng) * L, r + U(rng) * (W - 2 * r)};
            bool ok = true;
            for (const auto& q : pos) ok &= abs_sq(q - c) >= (2 * r + 0.02) * (2 * r + 0.02);
            if (ok) pos.push_back(c);
        }
        for (const auto& q : pos) {
            e->add_agent(q, r, 2.0);
            dir.push_back(U(rng) < bidir ? -1.0 : 1.0);
            vpref.push_back(std::clamp(speed(rng), 0.3, 2.0));
        }
        e->add_wall({-5, 0}, {L + 5, 0});
        e->add_wall({L + 5, W}, {-5, W});
        e->finalize();

        double sum_v = 0, sum_abs = 0, sum_dens = 0, step_ms = 0;
        long cnt = 0, dens_samples = 0, steps = 0;
        const double m0 = L / 3, m1 = 2 * L / 3;
        for (double t = 0; t < warmup + measure; t += p.dt) {
            for (int i = 0; i < e->size(); ++i) e->set_pref_velocity(i, {dir[i] * vpref[i], 0});
            double t0 = now_ms();
            e->step();
            step_ms += now_ms() - t0;
            ++steps;
            for (int i = 0; i < e->size(); ++i) {   // periodic boundary in x
                Vec2 q = e->position(i);
                if (q.x > L) e->set_position(i, {q.x - L, q.y});
                else if (q.x < 0) e->set_position(i, {q.x + L, q.y});
            }
            if (t < warmup) continue;
            int in_zone = 0;
            for (int i = 0; i < e->size(); ++i) {
                Vec2 q = e->position(i);
                if (q.x < m0 || q.x > m1) continue;
                ++in_zone;
                Vec2 v = e->velocity(i);
                sum_v += dir[i] * v.x;
                sum_abs += std::fabs(v.x);
                ++cnt;
            }
            sum_dens += in_zone / ((m1 - m0) * W);
            ++dens_samples;
        }
        CorridorRow row;
        row.engine = e->name();
        row.density_target = dens;
        row.density = dens_samples ? sum_dens / dens_samples : 0;
        row.mean_speed = cnt ? sum_v / cnt : 0;
        row.flow = row.density * (cnt ? sum_abs / cnt : 0);
        row.ms_per_step = steps ? step_ms / steps : 0;
        out.push_back(row);
    }
    return out;
}

// ---------------------------------------------------------------- entry point
int validate_main(const YamlNode& cfg, const std::string& out_dir) {
    std::filesystem::create_directories(out_dir);
    CrowdParams p = read_crowd_params(cfg["crowd"]);
    std::string scenario = cfg["scenario"].str("circle");
    std::string path = out_dir + "/validation_" + scenario + ".csv";
    std::ofstream f(path);
    if (!rvo2_available())
        std::printf("note: built without RVO2 (-DWITH_RVO2=OFF); only our engine is run\n");

    if (scenario == "circle") {
        // 1) exact agreement: same inputs -> same trajectories (up to float vs double rounding)
        if (rvo2_available()) {
            std::printf("Trajectory agreement with RVO2 (same start, lockstep):\n");
            for (int n : {2, 12, cfg["circle"]["agents"].integer(250)}) {
                Agreement ag = lockstep_agreement(p, n, 1500, 0.01);
                if (ag.first_divergence_step < 0)
                    std::printf("  %4d agents: identical for all %d steps (max difference %.6f m)\n", n, ag.steps,
                                ag.max_diff);
                else
                    std::printf("  %4d agents: identical until step %d, then diverge (chaotic crowding), max %.1f m\n",
                                n, ag.first_divergence_step, ag.max_diff);
            }
        }
        // 2) statistical agreement: many runs with tiny random start offsets
        const int reps = cfg["circle"]["repeats"].integer(10);
        f << "engine,repeat,finished,completion_s,mean_arrival_s,min_distance,overlap_ratio,ms_per_step\n";
        std::printf("\nStatistics over %d runs with jittered starts (mean +- sd):\n", reps);
        std::printf("%-10s %16s %16s %14s %12s %9s\n", "engine", "done [s]", "mean arrival [s]", "min dist [m]",
                    "overlap", "ms/step");
        for (bool rvo : {false, true}) {
            std::vector<double> done, arr, mind, ov, ms;
            std::string name;
            for (int rep = 1; rep <= reps; ++rep) {
                auto e = rvo ? make_rvo2_engine(p) : make_own_engine(p);
                if (!e) break;
                CircleResult r = run_circle(*e, cfg["circle"], p, rep);
                name = r.engine;
                f << r.engine << ',' << rep << ',' << r.finished << ',' << r.completion_s << ',' << r.mean_arrival_s
                  << ',' << r.min_distance << ',' << r.overlap_ratio << ',' << r.ms_per_step << '\n';
                done.push_back(r.completion_s); arr.push_back(r.mean_arrival_s); mind.push_back(r.min_distance);
                ov.push_back(100 * r.overlap_ratio); ms.push_back(r.ms_per_step);
            }
            if (done.empty()) continue;
            auto ms_sd = [](const std::vector<double>& v) {
                double m = 0, s2 = 0;
                for (double x : v) m += x;
                m /= v.size();
                for (double x : v) s2 += (x - m) * (x - m);
                return std::pair<double, double>{m, v.size() > 1 ? std::sqrt(s2 / (v.size() - 1)) : 0};
            };
            auto [d1, d2] = ms_sd(done); auto [a1, a2] = ms_sd(arr); auto [m1, m2] = ms_sd(mind);
            auto [o1, o2] = ms_sd(ov); auto [t1, t2] = ms_sd(ms);
            std::printf("%-10s %8.1f +- %5.1f %8.1f +- %5.1f %6.2f +- %4.2f %5.2f%%+-%4.2f %9.3f\n", name.c_str(), d1, d2,
                        a1, a2, m1, m2, o1, o2, t1);
            (void)t2;
        }
    } else if (scenario == "corridor") {
        f << "engine,density_target,density,mean_speed,flow,ms_per_step\n";
        std::printf("%-10s %8s %9s %11s %11s\n", "engine", "target", "density", "speed [m/s]", "flow [1/ms]");
        for (bool rvo : {false, true}) {
            for (const auto& r : run_corridor(rvo, cfg["corridor"], p)) {
                f << r.engine << ',' << r.density_target << ',' << r.density << ',' << r.mean_speed << ','
                  << r.flow << ',' << r.ms_per_step << '\n';
                std::printf("%-10s %8.2f %9.2f %11.3f %11.3f\n", r.engine.c_str(), r.density_target, r.density,
                            r.mean_speed, r.flow);
            }
        }
    } else {
        std::fprintf(stderr, "unknown validation scenario: %s\n", scenario.c_str());
        return 1;
    }
    std::printf("written: %s\n", path.c_str());
    return 0;
}

}  // namespace cm
