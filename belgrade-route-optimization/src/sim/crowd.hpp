// crowd.hpp — the pedestrian engine: agents, neighbor search and the parallel time step.
//
// Data layout is "structure of arrays" (one vector per attribute) so that the hot loops
// read memory contiguously; that matters for OpenMP scaling.
#pragma once

#include <cstdint>
#include <vector>

#include "geometry.hpp"
#include "orca.hpp"

namespace cm {

struct CrowdParams {
    double dt = 0.25;               // time step [s]
    double neighbor_dist = 3.0;     // how far an agent looks for neighbors [m]
    int max_neighbors = 10;         // at most this many neighbors are considered
    double time_horizon = 2.0;      // tau for agents [s]
    double time_horizon_obst = 1.0; // tau for walls [s]
    bool brute_force = false;       // O(n^2) neighbor search instead of the spatial hash (for benchmarks)
};

struct Wall {
    Vec2 a, b;
};

struct StepTiming {
    double grid_ms = 0, orca_ms = 0, move_ms = 0;
    double total() const { return grid_ms + orca_ms + move_ms; }
};

// Spatial hash: agents are bucketed by grid cell (cell size = neighbor_dist), so a neighbor
// query only inspects the 3x3 surrounding cells: O(n) per step instead of O(n^2).
class SpatialHash {
public:
    void build(const std::vector<Vec2>& pos, const std::vector<uint8_t>& active, double cell);
    // Calls f(j) for every agent j in the 3x3 cells around p (may include far ones; caller filters).
    template <class F>
    void for_each_near(const Vec2& p, F&& f) const;

private:
    uint32_t bucket(int64_t cx, int64_t cy) const;
    double cell_ = 1;
    uint32_t mask_ = 0;
    std::vector<uint32_t> start_, items_, keys_, fill_;
};

class CrowdSim {
public:
    explicit CrowdSim(const CrowdParams& p) : p_(p) {}

    int add_agent(const Vec2& pos, double radius, double max_speed);
    void add_wall(const Vec2& a, const Vec2& b) { walls_.push_back({a, b}); }
    void set_active(int i, bool on) { active_[i] = on; }
    bool active(int i) const { return active_[i] != 0; }
    void set_position(int i, const Vec2& p) { pos_[i] = p; }
    void set_velocity(int i, const Vec2& v) { vel_[i] = v; }
    void set_pref_velocity(int i, const Vec2& v) { pref_[i] = v; }
    void set_max_speed(int i, double s) { max_speed_[i] = s; }

    // One time step: rebuild neighbor structure, ORCA for every active agent (parallel), move.
    void step();

    int size() const { return static_cast<int>(pos_.size()); }
    int active_count() const;
    const Vec2& position(int i) const { return pos_[i]; }
    const Vec2& velocity(int i) const { return vel_[i]; }
    const Vec2& pref_velocity(int i) const { return pref_[i]; }
    double radius(int i) const { return radius_[i]; }
    const std::vector<Vec2>& positions() const { return pos_; }
    const std::vector<Wall>& walls() const { return walls_; }
    const CrowdParams& params() const { return p_; }
    const StepTiming& last_timing() const { return timing_; }
    double time() const { return time_; }

    // Neighbors of agent i (same rule as used inside step()); exposed for tests.
    std::vector<int> neighbors(int i) const;

private:
    Vec2 compute_velocity(int i, std::vector<std::pair<double, int>>& nb, std::vector<OrcaLine>& lines) const;
    void gather_neighbors(int i, std::vector<std::pair<double, int>>& nb) const;

    CrowdParams p_;
    std::vector<Vec2> pos_, vel_, pref_, new_vel_;
    std::vector<double> radius_, max_speed_;
    std::vector<uint8_t> active_;
    std::vector<Wall> walls_;
    SpatialHash hash_;
    // Scratch buffers of the serial path, kept between steps.
    std::vector<std::pair<double, int>> neighbor_buffer_;
    std::vector<OrcaLine> line_buffer_;
    StepTiming timing_;
    double time_ = 0;
};

// ---------------------------------------------------------------- template implementation
inline uint32_t SpatialHash::bucket(int64_t cx, int64_t cy) const {
    uint64_t h = static_cast<uint64_t>(cx) * 73856093ULL ^ static_cast<uint64_t>(cy) * 19349663ULL;
    return static_cast<uint32_t>(h) & mask_;
}

template <class F>
void SpatialHash::for_each_near(const Vec2& p, F&& f) const {
    if (start_.empty()) return;
    int64_t cx = static_cast<int64_t>(std::floor(p.x / cell_)), cy = static_cast<int64_t>(std::floor(p.y / cell_));
    uint32_t seen[9];
    int n_seen = 0;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy) {
            uint32_t b = bucket(cx + dx, cy + dy);
            bool dup = false;   // two cells can share a bucket: visit each bucket once
            for (int k = 0; k < n_seen; ++k) dup |= seen[k] == b;
            if (dup) continue;
            seen[n_seen++] = b;
            for (uint32_t k = start_[b]; k < start_[b + 1]; ++k) f(static_cast<int>(items_[k]));
        }
}

}  // namespace cm
