#include "statistics.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace hpc {
Statistics describe(const std::vector<double>& observations) {
    if (observations.size() < 2) throw std::invalid_argument("at least two observations required");
    double mean = 0, squared = 0;
    std::size_t n = 0;
    for (double x : observations) {
        if (!std::isfinite(x)) throw std::invalid_argument("observations must be finite");
        const double delta = x - mean;
        mean += delta / ++n;
        squared += delta * (x - mean);
    }
    auto sorted = observations;
    std::sort(sorted.begin(), sorted.end());
    const auto quantile = [&](double p) {
        const double index = p * (n - 1);
        const auto lo = static_cast<std::size_t>(index);
        return sorted[lo] + (index - lo) * (sorted[lo + 1] - sorted[lo]);
    };
    const double variance = squared / (n - 1);
    const double sd = std::sqrt(variance);
    const double half_width = 1.96 * sd / std::sqrt(static_cast<double>(n));
    return {mean, variance, sd, quantile(0.5), quantile(0.05), quantile(0.95),
            mean - half_width, mean + half_width};
}
} // namespace hpc
