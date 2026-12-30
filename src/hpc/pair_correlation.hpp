#pragma once
#include "risk_metrics.hpp"
#include <cmath>
#include <limits>
#include <stdexcept>
namespace hpc {
inline double pair_correlation(const std::vector<double>& x) {
    if (x.size() < 4 || x.size() % 2) throw std::invalid_argument("need pairs");
    std::vector<std::vector<double>> pairs;
    for (size_t i = 0; i < x.size(); i += 2) pairs.push_back({x[i], x[i + 1]});
    const auto c = leg_covariance(pairs);
    const double scale = std::sqrt(c[0][0] * c[1][1]);
    return scale > 0 ? c[0][1] / scale : std::numeric_limits<double>::quiet_NaN();
}
} // namespace hpc
