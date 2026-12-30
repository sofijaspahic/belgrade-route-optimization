#pragma once

#include <vector>

namespace hpc {

struct RiskMetrics {
    double mean = 0;
    double variance = 0;
    double deadline_probability = 0; // P(total time > deadline)
    double var95 = 0;
    double cvar95 = 0;
    double expected_excess = 0; // unconditional E[(X - deadline)+]
    std::size_t tail_count = 0; // positive-mass atoms used, including the fractional boundary
    double tail_mass = 0;
};

// A row holds all leg times from one scenario. Optional weights are relative
// probability masses, normalized internally. Variance describes this distribution.
RiskMetrics summarize_risk(const std::vector<double>& totals, double deadline,
                           const std::vector<double>& weights = {});
std::vector<std::vector<double>> leg_covariance(
    const std::vector<std::vector<double>>& legs_by_scenario,
    const std::vector<double>& weights = {});

} // namespace hpc
