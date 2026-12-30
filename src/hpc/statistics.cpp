#include "statistics.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace hpc {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Welford's update; stable for long samples with a small relative spread.
struct Moments {
    std::size_t count = 0;
    double mean = 0, sum_squared = 0;

    void add(double value) {
        const double delta = value - mean;
        mean += delta / static_cast<double>(++count);
        sum_squared += delta * (value - mean);
    }
    double variance() const {
        return count > 1 ? sum_squared / static_cast<double>(count - 1) : kNaN;
    }
    double half_width() const {
        return count > 1 ? student_t95(count - 1) * std::sqrt(variance() / static_cast<double>(count)) : kNaN;
    }
};

// P(|T| < t) for integer degrees of freedom: finite series 26.7.3-4 in
// Abramowitz & Stegun, Handbook of Mathematical Functions.
double central_probability(double t, std::size_t degrees) {
    const double angle = std::atan(t / std::sqrt(static_cast<double>(degrees)));
    const double cosine = std::cos(angle), sine = std::sin(angle);
    const bool odd = degrees % 2 == 1;
    double term = odd ? cosine : 1.0, sum = degrees == 1 ? 0.0 : term;
    for (std::size_t k = odd ? 3 : 2; k + 2 <= degrees; k += 2) {
        term *= cosine * cosine * static_cast<double>(k - 1) / static_cast<double>(k);
        sum += term;
    }
    return odd ? 2 / std::acos(-1.0) * (angle + sine * sum) : sine * sum;
}

} // namespace

double student_t95(std::size_t degrees) {
    if (degrees == 0) throw std::invalid_argument("t interval needs at least two observations");
    if (degrees > 100000) return 1.959963984540054;
    double low = 1.9, high = 12.8;
    for (int i = 0; i < 60; ++i) {
        const double middle = 0.5 * (low + high);
        (central_probability(middle, degrees) < 0.95 ? low : high) = middle;
    }
    return 0.5 * (low + high);
}

double percentile(const std::vector<double>& sorted, double probability) {
    if (sorted.empty()) return kNaN;
    if (!(probability >= 0 && probability <= 1)) throw std::invalid_argument("percentile must be in [0, 1]");
    const double position = probability * static_cast<double>(sorted.size() - 1);
    const auto below = static_cast<std::size_t>(position);
    const auto above = std::min(below + 1, sorted.size() - 1);
    return sorted[below] + (position - static_cast<double>(below)) * (sorted[above] - sorted[below]);
}

SampleSummary summarize_sample(const std::vector<double>& values) {
    SampleSummary result;
    Moments moments;
    std::vector<double> sorted;
    for (const double value : values) {
        if (std::isnan(value) || value < 0) throw std::invalid_argument("travel times must be nonnegative numbers");
        if (std::isinf(value)) { ++result.missing; continue; }
        moments.add(value);
        sorted.push_back(value);
    }
    std::sort(sorted.begin(), sorted.end());
    result.count = moments.count;
    result.mean = moments.count ? moments.mean : kNaN;
    result.variance = moments.variance();
    result.standard_deviation = std::sqrt(result.variance);
    result.minimum = percentile(sorted, 0);
    result.p05 = percentile(sorted, 0.05);
    result.p25 = percentile(sorted, 0.25);
    result.median = percentile(sorted, 0.5);
    result.p75 = percentile(sorted, 0.75);
    result.p95 = percentile(sorted, 0.95);
    result.maximum = percentile(sorted, 1);
    result.ci95_low = result.mean - moments.half_width();
    result.ci95_high = result.mean + moments.half_width();
    return result;
}

std::vector<ConvergencePoint> convergence(const std::vector<double>& values) {
    std::vector<ConvergencePoint> points;
    Moments moments;
    for (const double value : values) {
        if (!std::isfinite(value)) throw std::invalid_argument("convergence needs finite values");
        moments.add(value);
        if (moments.count < 2) continue;
        const double half = moments.half_width();
        points.push_back({moments.count, moments.mean, std::sqrt(moments.variance()),
                          moments.mean - half, moments.mean + half});
    }
    return points;
}

} // namespace hpc
