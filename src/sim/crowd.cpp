#include "crowd.hpp"

#include <algorithm>
#include <chrono>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace cm {

using Clock = std::chrono::steady_clock;
static double ms_since(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

// ---------------------------------------------------------------- SpatialHash
void SpatialHash::build(const std::vector<Vec2>& pos, const std::vector<uint8_t>& active, double cell) {
    cell_ = cell;
    size_t n = pos.size();
    uint32_t table = 1024;
    while (table < 2 * n) table <<= 1;   // power of two -> bucket = hash & mask
    mask_ = table - 1;
    keys_.resize(n);
    start_.assign(table + 1, 0);
    // counting sort by bucket: count, prefix sum, scatter
    for (size_t i = 0; i < n; ++i) {
        if (!active[i]) continue;
        keys_[i] = bucket(static_cast<int64_t>(std::floor(pos[i].x / cell)),
                          static_cast<int64_t>(std::floor(pos[i].y / cell)));
        ++start_[keys_[i] + 1];
    }
    for (uint32_t b = 0; b < table; ++b) start_[b + 1] += start_[b];
    items_.resize(start_[table]);
    fill_.assign(start_.begin(), start_.end() - 1);
    for (size_t i = 0; i < n; ++i)
        if (active[i]) items_[fill_[keys_[i]]++] = static_cast<uint32_t>(i);
}

// ---------------------------------------------------------------- CrowdSim
int CrowdSim::add_agent(const Vec2& pos, double radius, double max_speed) {
    pos_.push_back(pos);
    vel_.push_back({0, 0});
    pref_.push_back({0, 0});
    new_vel_.push_back({0, 0});
    radius_.push_back(radius);
    max_speed_.push_back(max_speed);
    active_.push_back(1);
    return static_cast<int>(pos_.size()) - 1;
}

int CrowdSim::active_count() const {
    return static_cast<int>(std::count(active_.begin(), active_.end(), uint8_t{1}));
}

// Fills nb with up to max_neighbors (dist^2, index) pairs, nearest first; ties broken by index
// so that the result does not depend on the order of the scan (determinism).
void CrowdSim::gather_neighbors(int i, std::vector<std::pair<double, int>>& nb) const {
    nb.clear();
    const double range_sq = p_.neighbor_dist * p_.neighbor_dist;
    const size_t k_max = static_cast<size_t>(p_.max_neighbors);
    auto consider = [&](int j) {
        if (j == i || !active_[j]) return;
        double d = abs_sq(pos_[j] - pos_[i]);
        if (d >= range_sq) return;
        std::pair<double, int> c{d, j};
        if (nb.size() == k_max && !(c < nb.back())) return;
        auto it = std::upper_bound(nb.begin(), nb.end(), c);
        nb.insert(it, c);
        if (nb.size() > k_max) nb.pop_back();
    };
    if (p_.brute_force) {
        for (int j = 0; j < size(); ++j) consider(j);
    } else {
        hash_.for_each_near(pos_[i], consider);
    }
}

std::vector<int> CrowdSim::neighbors(int i) const {
    std::vector<std::pair<double, int>> nb;
    gather_neighbors(i, nb);
    std::vector<int> out;
    for (auto& [d, j] : nb) out.push_back(j);
    return out;
}

Vec2 CrowdSim::compute_velocity(int i, std::vector<std::pair<double, int>>& nb, std::vector<OrcaLine>& lines) const {
    lines.clear();
    const double r = radius_[i];
    // 1) walls first: they are hard constraints
    const double reach = p_.time_horizon_obst * max_speed_[i] + r;
    for (const auto& w : walls_) {
        OrcaLine l;
        if (orca_wall_line(pos_[i], r, w.a, w.b, p_.time_horizon_obst, p_.dt, reach, &l)) lines.push_back(l);
    }
    const size_t num_hard = lines.size();
    // 2) one half-plane per neighbor
    gather_neighbors(i, nb);
    for (auto& [d, j] : nb)
        lines.push_back(orca_agent_line(vel_[i], pos_[j] - pos_[i], vel_[i] - vel_[j], r + radius_[j],
                                        p_.time_horizon, p_.dt));
    // 3) closest feasible velocity to the preferred one
    Vec2 result;
    size_t fail = linear_program2(lines, max_speed_[i], pref_[i], false, &result);
    if (fail < lines.size()) linear_program3(lines, num_hard, fail, max_speed_[i], &result);
    return result;
}

void CrowdSim::step() {
    auto t0 = Clock::now();
    if (!p_.brute_force) hash_.build(pos_, active_, p_.neighbor_dist);
    timing_.grid_ms = ms_since(t0);

    auto t1 = Clock::now();
    const int n = size();
    // Each agent reads only the OLD state (pos_, vel_) and writes only new_vel_[i]:
    // the iterations are independent, so the loop parallelizes without locks, and the
    // result is identical for any number of threads.
    //
    // A parallel region costs a team setup even with one thread. Inside a Monte
    // Carlo batch the scenarios are already parallel, so the plain loop is used.
#ifdef _OPENMP
    const bool parallel = !omp_in_parallel() && omp_get_max_threads() > 1;
#else
    const bool parallel = false;
#endif
    if (parallel) {
#pragma omp parallel
        {
            std::vector<std::pair<double, int>> nb;   // per-thread scratch buffers
            std::vector<OrcaLine> lines;
            nb.reserve(static_cast<size_t>(p_.max_neighbors) + 1);
#pragma omp for schedule(dynamic, 64)
            for (int i = 0; i < n; ++i) {
                if (active_[i]) new_vel_[i] = compute_velocity(i, nb, lines);
            }
        }
    } else {
        for (int i = 0; i < n; ++i)
            if (active_[i]) new_vel_[i] = compute_velocity(i, neighbor_buffer_, line_buffer_);
    }
    timing_.orca_ms = ms_since(t1);

    auto t2 = Clock::now();
    const auto move = [&](int i) {
        if (!active_[i]) return;
        vel_[i] = new_vel_[i];
        pos_[i] += vel_[i] * p_.dt;
    };
    if (parallel) {
#pragma omp parallel for schedule(static)
        for (int i = 0; i < n; ++i) move(i);
    } else {
        for (int i = 0; i < n; ++i) move(i);
    }
    timing_.move_ms = ms_since(t2);
    time_ += p_.dt;
}

}  // namespace cm
