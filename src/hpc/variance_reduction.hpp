#pragma once

#include <cstddef>
#include <functional>
#include <random>

namespace hpc {

using ScalarResponse = std::function<double(double)>;

struct MeanEstimate {
    double mean;
    double standard_error;
    std::size_t evaluations;
    double pair_correlation; // NaN when undefined or no pairs are used.
};

MeanEstimate estimate_plain(std::mt19937_64& rng, std::size_t evaluations,
                            const ScalarResponse& response);
MeanEstimate estimate_antithetic(std::mt19937_64& rng, std::size_t evaluations,
                                 const ScalarResponse& response);

} // namespace hpc
