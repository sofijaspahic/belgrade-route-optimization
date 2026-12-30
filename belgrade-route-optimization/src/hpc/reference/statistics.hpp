#pragma once
#include <vector>

namespace hpc {
struct Statistics {
    double mean, sample_variance, sd, median, p05, p95, ci_low, ci_high;
};
Statistics describe(const std::vector<double>& observations);
} // namespace hpc
