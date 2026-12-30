#pragma once

#include "monte_carlo.hpp"
#include <limits>

namespace hpc {

enum class Sampling { Plain, Antithetic, Stratified };
constexpr double unavailable = std::numeric_limits<double>::quiet_NaN();

struct Stratum {
    double lower, upper, probability;
    int count = 0;
};

struct SamplingPlan {
    Sampling method;
    std::vector<Stratum> strata;
    std::vector<std::size_t> membership;
    std::vector<double> weights;
};

// Order is nested: a larger plan preserves earlier assignments, not their weights.
SamplingPlan sampling_plan(Sampling method, int n, const std::vector<double>& boundaries,
                           bool require_variance = true);
std::vector<Scenario> draw_block(const SamplingPlan& plan, std::uint64_t input_seed,
                                 std::uint64_t first_seed, int offset = 0);

struct Moments {
    int n = 0;
    double mean = 0, m2 = 0;
    void add(double x);
    double variance() const { return n > 1 ? m2 / (n - 1) : unavailable; }
};

struct Estimate {
    RiskMetrics risk;
    std::vector<Moments> within;
    double estimator_variance = unavailable;
    double se = unavailable, low = unavailable, high = unavailable;
    double individual_late = unavailable;
    double incomplete = 0, individual_incomplete = 0;
    bool complete = true;
};

double design_variance(const SamplingPlan& plan, const std::vector<double>& unit_variances);
Estimate estimate_sample(const SamplingPlan& plan, const std::vector<double>& times, double deadline,
                         double critical = 1.96);
Estimate estimate_tours(const SamplingPlan& plan, const std::vector<ScenarioResult>& results, double deadline,
                        double critical = 1.96);

} // namespace hpc
