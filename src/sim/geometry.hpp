// geometry.hpp — 2D vector math used by the whole simulator.
#pragma once

#include <cmath>

namespace cm {

inline constexpr double pi = 3.141592653589793238462643383279502884;

struct Vec2 {
    double x = 0, y = 0;
    Vec2() = default;
    Vec2(double x_, double y_) : x(x_), y(y_) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator-() const { return {-x, -y}; }
    Vec2 operator*(double s) const { return {x * s, y * s}; }
    Vec2 operator/(double s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }
};

inline Vec2 operator*(double s, const Vec2& v) { return v * s; }
inline double dot(const Vec2& a, const Vec2& b) { return a.x * b.x + a.y * b.y; }
// 2D cross product (determinant): > 0 if b is counter-clockwise from a.
inline double det(const Vec2& a, const Vec2& b) { return a.x * b.y - a.y * b.x; }
inline double abs_sq(const Vec2& v) { return dot(v, v); }
inline double norm(const Vec2& v) { return std::sqrt(abs_sq(v)); }
inline Vec2 normalize(const Vec2& v) {
    double n = norm(v);
    return n > 1e-12 ? v / n : Vec2{0, 0};
}

// Squared distance from point p to segment [a, b].
inline double dist_sq_point_segment(const Vec2& a, const Vec2& b, const Vec2& p) {
    Vec2 ab = b - a;
    double len_sq = abs_sq(ab);
    double t = len_sq > 0 ? dot(p - a, ab) / len_sq : 0.0;
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    return abs_sq(p - (a + ab * t));
}

// Local metric projection around a reference point (equirectangular, fine for a city).
struct Projection {
    double lat0 = 44.815, lon0 = 20.455;
    Vec2 to_xy(double lat, double lon) const {
        const double R = 6371000.0, D = pi / 180.0;
        return {(lon - lon0) * D * R * std::cos(lat0 * D), (lat - lat0) * D * R};
    }
};

}  // namespace cm
