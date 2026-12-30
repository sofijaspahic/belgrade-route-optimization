#include "orca.hpp"

#include <algorithm>
#include <limits>

namespace cm {

namespace {
constexpr double EPS = 1e-9;

// Optimizes along line `lines[k]` subject to lines[0..k) and the speed disc.
bool linear_program1(const std::vector<OrcaLine>& lines, size_t k, double radius, const Vec2& opt,
                     bool direction_opt, Vec2* result) {
    const OrcaLine& line = lines[k];
    double dp = dot(line.point, line.direction);
    double disc = dp * dp + radius * radius - abs_sq(line.point);
    if (disc < 0) return false;   // the line misses the max-speed disc entirely
    double s = std::sqrt(disc);
    double t_left = -dp - s, t_right = -dp + s;

    for (size_t i = 0; i < k; ++i) {
        double denom = det(line.direction, lines[i].direction);
        double numer = det(lines[i].direction, line.point - lines[i].point);
        if (std::fabs(denom) <= EPS) {      // parallel lines
            if (numer < 0) return false;    // ... and on the forbidden side
            continue;
        }
        double t = numer / denom;
        if (denom >= 0) t_right = std::min(t_right, t);
        else t_left = std::max(t_left, t);
        if (t_left > t_right) return false;
    }

    if (direction_opt) {   // optimize a direction: take the extreme point
        *result = line.point + line.direction * (dot(opt, line.direction) > 0 ? t_right : t_left);
    } else {               // optimize closest point: project and clamp
        double t = dot(line.direction, opt - line.point);
        t = std::clamp(t, t_left, t_right);
        *result = line.point + line.direction * t;
    }
    return true;
}
}  // namespace

OrcaLine orca_agent_line(const Vec2& vel_i, const Vec2& rel_pos, const Vec2& rel_vel, double r, double tau,
                         double dt) {
    OrcaLine line;
    const double dist_sq = abs_sq(rel_pos);
    const double r_sq = r * r;
    Vec2 u;

    if (dist_sq > r_sq) {
        // No collision yet. w = relative velocity seen from the center of the cut-off circle.
        Vec2 w = rel_vel - rel_pos / tau;
        double w_len_sq = abs_sq(w);
        double dot1 = dot(w, rel_pos);
        if (dot1 < 0 && dot1 * dot1 > r_sq * w_len_sq) {
            // Closest boundary point is on the cut-off circle (collision would happen after tau).
            double w_len = std::sqrt(w_len_sq);
            Vec2 unit_w = w / w_len;
            line.direction = {unit_w.y, -unit_w.x};
            u = unit_w * (r / tau - w_len);
        } else {
            // Closest boundary point is on one of the two legs of the velocity-obstacle cone.
            double leg = std::sqrt(dist_sq - r_sq);
            if (det(rel_pos, w) > 0) {   // left leg
                line.direction = Vec2{rel_pos.x * leg - rel_pos.y * r, rel_pos.x * r + rel_pos.y * leg} / dist_sq;
            } else {                     // right leg
                line.direction = -Vec2{rel_pos.x * leg + rel_pos.y * r, -rel_pos.x * r + rel_pos.y * leg} / dist_sq;
            }
            double dot2 = dot(rel_vel, line.direction);
            u = line.direction * dot2 - rel_vel;
        }
    } else {
        // Already overlapping: resolve within one time step.
        Vec2 w = rel_vel - rel_pos / dt;
        double w_len = norm(w);
        Vec2 unit_w = w_len > EPS ? w / w_len : Vec2{1, 0};
        line.direction = {unit_w.y, -unit_w.x};
        u = unit_w * (r / dt - w_len);
    }
    // Reciprocity: each agent takes half of the needed change.
    line.point = vel_i + u * 0.5;
    return line;
}

bool orca_wall_line(const Vec2& p, double r, const Vec2& a, const Vec2& b, double tau, double dt,
                    double max_reach, OrcaLine* out) {
    double d_sq = dist_sq_point_segment(a, b, p);
    if (d_sq > max_reach * max_reach) return false;
    // closest point on the wall and the unit normal pointing from the agent to the wall
    Vec2 ab = b - a;
    double len_sq = abs_sq(ab);
    double t = len_sq > 0 ? std::clamp(dot(p - a, ab) / len_sq, 0.0, 1.0) : 0.0;
    Vec2 c = a + ab * t;
    double d = std::sqrt(d_sq);
    Vec2 n = d > EPS ? (c - p) / d : Vec2{0, 1};
    // allowed: v . n <= s  (approach the wall at most this fast)
    double s = d > r ? (d - r) / tau : (d - r) / dt;
    out->point = n * s;
    out->direction = {-n.y, n.x};
    return true;
}

size_t linear_program2(const std::vector<OrcaLine>& lines, double max_speed, const Vec2& pref_vel,
                       bool direction_opt, Vec2* result) {
    if (direction_opt) *result = pref_vel * max_speed;   // pref_vel is a unit direction here
    else if (abs_sq(pref_vel) > max_speed * max_speed) *result = normalize(pref_vel) * max_speed;
    else *result = pref_vel;

    for (size_t i = 0; i < lines.size(); ++i) {
        if (det(lines[i].direction, lines[i].point - *result) > 0) {   // current result violates line i
            Vec2 previous = *result;
            if (!linear_program1(lines, i, max_speed, pref_vel, direction_opt, result)) {
                *result = previous;
                return i;
            }
        }
    }
    return lines.size();
}

void linear_program3(const std::vector<OrcaLine>& lines, size_t num_hard, size_t begin, double max_speed,
                     Vec2* result) {
    double distance = 0;   // current maximum violation
    std::vector<OrcaLine> projected;
    for (size_t i = begin; i < lines.size(); ++i) {
        if (det(lines[i].direction, lines[i].point - *result) <= distance) continue;
        // Re-solve: keep hard lines, and for every earlier soft line j add the bisector of i and j.
        projected.assign(lines.begin(), lines.begin() + static_cast<long>(num_hard));
        for (size_t j = num_hard; j < i; ++j) {
            OrcaLine pl;
            double d = det(lines[i].direction, lines[j].direction);
            if (std::fabs(d) <= EPS) {
                if (dot(lines[i].direction, lines[j].direction) > 0) continue;   // same direction
                pl.point = (lines[i].point + lines[j].point) * 0.5;               // opposite direction
            } else {
                pl.point = lines[i].point +
                           lines[i].direction * (det(lines[j].direction, lines[i].point - lines[j].point) / d);
            }
            pl.direction = normalize(lines[j].direction - lines[i].direction);
            projected.push_back(pl);
        }
        Vec2 previous = *result;
        Vec2 push_dir{-lines[i].direction.y, lines[i].direction.x};   // optimize perpendicular to line i
        if (linear_program2(projected, max_speed, push_dir, true, result) < projected.size()) {
            *result = previous;   // should not happen in theory; keep the old value for robustness
        }
        distance = det(lines[i].direction, lines[i].point - *result);
    }
}

}  // namespace cm
