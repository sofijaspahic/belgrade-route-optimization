#include "variance_reduction.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace hpc {
namespace {

struct Moments {
    std::size_t count = 0;
    double mean = 0;
    double sum_squared = 0;

    void add(double value) {
        const double delta = value - mean;
        mean += delta / ++count;
        sum_squared += delta * (value - mean);
    }

    double standard_error() const {
        return std::sqrt(std::max(0.0, sum_squared) / (count - 1) / count);
    }
};

double uniform(std::mt19937_64& rng) {
    // Use the same 53 random bits on every C++ standard library.
    return static_cast<double>(rng() >> 11) * 0x1.0p-53;
}

double evaluate(const ScalarResponse& response, double u) {
    const double value = response(u);
    if (!std::isfinite(value)) throw std::domain_error("response must be finite");
    return value;
}

} // namespace

MeanEstimate estimate_plain(std::mt19937_64& rng, std::size_t evaluations,
                            const ScalarResponse& response) {
    if (evaluations < 2) throw std::invalid_argument("plain MC needs at least two evaluations");
    Moments samples;
    for (std::size_t i = 0; i < evaluations; ++i)
        samples.add(evaluate(response, uniform(rng)));
    return {samples.mean, samples.standard_error(), evaluations,
            std::numeric_limits<double>::quiet_NaN()};
}

MeanEstimate estimate_antithetic(std::mt19937_64& rng, std::size_t evaluations,
                                 const ScalarResponse& response) {
    if (evaluations < 4 || evaluations % 2 != 0)
        throw std::invalid_argument("antithetic MC needs an even budget of at least four evaluations");

    Moments pairs, first, second;
    double cross = 0;
    for (std::size_t i = 0; i < evaluations / 2; ++i) {
        const double u = uniform(rng);
        const double x = evaluate(response, u);
        const double y = evaluate(response, 1 - u);
        const double dx = x - first.mean;
        first.add(x);
        second.add(y);
        cross += dx * (y - second.mean);
        pairs.add(0.5 * x + 0.5 * y);
    }
    const double scale = std::sqrt(std::max(0.0, first.sum_squared))
                         * std::sqrt(std::max(0.0, second.sum_squared));
    const double correlation = scale > 0 ? std::clamp(cross / scale, -1.0, 1.0)
                                        : std::numeric_limits<double>::quiet_NaN();
    return {pairs.mean, pairs.standard_error(), evaluations, correlation};
}

} // namespace hpc
