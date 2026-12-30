#include "risk_metrics.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace hpc {
namespace {

// Compensated sums keep an exact percentile boundary stable even on MSVC
// where long double has the same precision as double.
struct MassSum {
    double value = 0, error = 0;
    void add(double x) {
        const double y = x - error;
        const double next = value + y;
        error = (next - value) - y;
        value = next;
    }
};

std::vector<double> probabilities(std::size_t count, const std::vector<double>& weights) {
    if (count == 0 || (!weights.empty() && weights.size() != count))
        throw std::invalid_argument("expected a nonempty sample and one weight per scenario");
    if (weights.empty()) return std::vector<double>(count, 1.0 / count);

    MassSum sum;
    for (double weight : weights) {
        if (!std::isfinite(weight) || weight < 0)
            throw std::invalid_argument("scenario weights must be finite and nonnegative");
        sum.add(weight);
    }
    if (!std::isfinite(sum.value) || sum.value <= 0)
        throw std::invalid_argument("scenario weights must have a finite positive sum");

    auto result = weights;
    for (double& weight : result) weight /= sum.value;
    return result;
}

void require_valid_time(double time) {
    if (!std::isfinite(time) || time < 0)
        throw std::invalid_argument("travel times must be finite and nonnegative");
}

} // namespace

RiskMetrics summarize_risk(const std::vector<double>& totals, double deadline,
                           const std::vector<double>& weights) {
    require_valid_time(deadline);
    const auto p = probabilities(totals.size(), weights);
    RiskMetrics result;
    std::vector<std::pair<double, double>> distribution;
    for (std::size_t i = 0; i < totals.size(); ++i) {
        const double time = totals[i];
        require_valid_time(time);
        result.mean += p[i] * time;
        if (time > deadline) result.deadline_probability += p[i];
        result.expected_excess += p[i] * std::max(0.0, time - deadline);
        if (p[i] > 0) distribution.emplace_back(time, p[i]);
    }

    std::sort(distribution.begin(), distribution.end());
    constexpr double confidence = 0.95;
    if (weights.empty()) {
        // ceil(0.95 * n) = n - floor(n / 20), computed exactly.
        const auto n = distribution.size();
        result.var95 = distribution[n - n / 20 - 1].first;
    } else {
        MassSum cumulative;
        for (const auto& [time, mass] : distribution) {
            result.var95 = time;
            cumulative.add(mass);
            if (cumulative.value >= confidence - 2 * std::numeric_limits<double>::epsilon()) break;
        }
    }

    for (const auto& [time, mass] : distribution) {
        const double centered = time - result.mean;
        result.variance += mass * centered * centered;
    }
    // Integrate exactly the upper 5%, splitting the last atom if necessary.
    constexpr double tail = 0.05;
    MassSum used, integral;
    for (auto it = distribution.rbegin(); it != distribution.rend() && used.value < tail; ++it) {
        const double take = std::min(it->second, tail - used.value);
        if (take > 0 && (tail - used.value) > 2 * std::numeric_limits<double>::epsilon())
            ++result.tail_count;
        integral.add(take * it->first);
        used.add(take);
    }
    result.tail_mass = used.value;
    result.cvar95 = integral.value / tail;
    return result;
}

std::vector<std::vector<double>> leg_covariance(
    const std::vector<std::vector<double>>& legs_by_scenario,
    const std::vector<double>& weights) {
    const auto p = probabilities(legs_by_scenario.size(), weights);
    const auto leg_count = legs_by_scenario.front().size();
    if (leg_count == 0) throw std::invalid_argument("expected at least one route leg");
    std::vector<double> means(leg_count);
    for (std::size_t s = 0; s < p.size(); ++s) {
        const auto& legs = legs_by_scenario[s];
        if (legs.size() != leg_count)
            throw std::invalid_argument("every scenario must have the same number of legs");
        for (std::size_t i = 0; i < leg_count; ++i) {
            require_valid_time(legs[i]);
            means[i] += p[s] * legs[i];
        }
    }

    std::vector<std::vector<double>> covariance(leg_count, std::vector<double>(leg_count));
    for (std::size_t i = 0; i < leg_count; ++i) {
        for (std::size_t j = i; j < leg_count; ++j) {
            for (std::size_t s = 0; s < p.size(); ++s) {
                const auto& legs = legs_by_scenario[s];
                covariance[i][j] += p[s] * (legs[i] - means[i]) * (legs[j] - means[j]);
            }
            covariance[j][i] = covariance[i][j];
        }
    }
    return covariance;
}

} // namespace hpc
