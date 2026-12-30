#pragma once
#include "stratified.hpp"

namespace hpc::adaptive {

struct Budget {
    int pilot, minimum, maximum; // maximum includes the pilot
};
struct Limits { int low, high; };
struct Decision {
    double approximate = 0;
    double requested = 0; // when lower_bound is true, the exact minimum is at least this large
    int main = 0;
    bool limited = false, zero = false, lower_bound = false;
    double predicted = unavailable;
};

double critical_value(double confidence);
Limits validate_budget(Sampling method, const Budget& budget, const std::vector<double>& bounds);
Decision choose(Sampling method, const Budget& budget, const std::vector<double>& bounds,
                const std::vector<double>& variances, double epsilon, double critical);
bool achieved(const Estimate& estimate, double critical, double epsilon);

enum class Phase { Pilot, Main, Fixed, Matched };
struct Seeds { std::uint64_t input, simulator; };
Seeds seeds(int master, int rep, int method, Phase phase, int stride);
} // namespace hpc::adaptive
