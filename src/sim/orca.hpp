// orca.hpp — Optimal Reciprocal Collision Avoidance (ORCA), our own implementation.
//
// Reference: J. van den Berg, S. J. Guy, M. Lin, D. Manocha, "Reciprocal n-Body Collision
// Avoidance", Robotics Research (ISRR 2009), Springer 2011. RVO2 is the authors' library;
// this file re-implements the same published algorithm so that we can study, modify and
// parallelize it ourselves, and compare our results against RVO2 (see src/sim/validation.*).
//
// Idea in one paragraph: for every neighbor j, agent i computes a half-plane of velocities
// that are guaranteed collision-free for the next `time_horizon` seconds, assuming j takes
// half of the responsibility for avoiding the collision ("reciprocal"). The new velocity is
// the point inside the intersection of all half-planes (and the max-speed disc) that is
// closest to the preferred velocity: a small 2D linear program. If the program is
// infeasible (dense crowd), we pick the velocity that violates the constraints the least.
#pragma once

#include <vector>

#include "geometry.hpp"

namespace cm {

// A half-plane in velocity space. Allowed velocities lie to the LEFT of `direction`
// when standing at `point`, i.e.  det(direction, point - v) <= 0.
struct OrcaLine {
    Vec2 point, direction;
};

// ORCA half-plane induced by another agent.
//   rel_pos = p_j - p_i, rel_vel = v_i - v_j, r = r_i + r_j, tau = time horizon, dt = time step.
OrcaLine orca_agent_line(const Vec2& vel_i, const Vec2& rel_pos, const Vec2& rel_vel, double r, double tau,
                         double dt);

// Half-plane that keeps an agent at position p with radius r from hitting a straight wall
// [a, b] within tau seconds. Simplification compared to RVO2, which treats the corners of
// polygonal obstacles exactly; for straight walls (corridors) both are equivalent.
// Returns false when the wall is too far away to matter.
bool orca_wall_line(const Vec2& p, double r, const Vec2& a, const Vec2& b, double tau, double dt,
                    double max_reach, OrcaLine* out);

// Solves the 2D linear program. Returns lines.size() on success, otherwise the index of the
// first line that could not be satisfied (result then holds the best velocity found so far).
size_t linear_program2(const std::vector<OrcaLine>& lines, double max_speed, const Vec2& pref_vel,
                       bool direction_opt, Vec2* result);

// Fallback for infeasible programs: minimize the maximum violation of lines [begin, end),
// while the first `num_hard` lines (walls) are kept as hard constraints.
void linear_program3(const std::vector<OrcaLine>& lines, size_t num_hard, size_t begin, double max_speed,
                     Vec2* result);

}  // namespace cm
