#pragma once

#include <cstddef>
#include <vector>

namespace hpc {

// Basic statistics of an i.i.d. sample. Unlike summarize_risk, which divides by
// N, the variance here is the unbiased sample variance (division by N - 1).
// Fields that need more observations than available are NaN.
struct SampleSummary {
    std::size_t count = 0;   // finite observations used below
    std::size_t missing = 0; // +infinity entries (no route); never treated as 0
    double mean = 0;
    double variance = 0;
    double standard_deviation = 0;
    double minimum = 0, p05 = 0, p25 = 0, median = 0, p75 = 0, p95 = 0, maximum = 0;
    double ci95_low = 0, ci95_high = 0; // Student t interval of the mean
};

// Statistics are conditional on the route being available. NaN, -infinity and
// negative times are rejected.
SampleSummary summarize_sample(const std::vector<double>& values);

// Linear interpolation between order statistics (type 7: numpy/Excel default).
double percentile(const std::vector<double>& sorted, double probability);

// Two-sided 95% critical value of Student's t distribution.
double student_t95(std::size_t degrees_of_freedom);

struct ConvergencePoint {
    std::size_t count;
    double mean, standard_deviation, ci95_low, ci95_high;
};

// Running estimates for the first 2, 3, ..., N observations.
std::vector<ConvergencePoint> convergence(const std::vector<double>& values);

} // namespace hpc
