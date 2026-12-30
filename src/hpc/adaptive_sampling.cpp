#include "adaptive_sampling.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace hpc::adaptive {

double critical_value(double confidence) {
    if (!(confidence > 0 && confidence < 1)) throw std::invalid_argument("confidence must be in (0,1)");
    if (confidence == 0.95) return 1.96; // Task 1 convention
    const double z = inverse_normal(0.5 + 0.5*confidence);
    if (!(z > 0)) throw std::invalid_argument("unrepresentable confidence");
    return z;
}

Limits validate_budget(Sampling method, const Budget& budget, const std::vector<double>& bounds) {
    if (budget.minimum < 1 || budget.pilot < 1 || budget.maximum <= budget.pilot)
        throw std::invalid_argument("invalid pilot, minimum or total budget");
    const int required = method == Sampling::Stratified ? 2*(static_cast<int>(bounds.size())-1)
                       : method == Sampling::Antithetic ? 4 : 2;
    int low = std::max(required, budget.minimum), high = budget.maximum - budget.pilot;
    if (low > high) throw std::invalid_argument("total budget cannot fund pilot and minimum");
    if (method == Sampling::Antithetic) {
        low += low % 2;
        high -= high % 2;
    }
    if (low > high) throw std::invalid_argument("no complete pair fits main budget");
    sampling_plan(method, budget.pilot, bounds);
    sampling_plan(method, low, bounds);
    return {low, high};
}

Decision choose(Sampling method, const Budget& budget, const std::vector<double>& bounds,
                const std::vector<double>& variances, double epsilon, double critical) {
    if (!(epsilon > 0 && std::isfinite(epsilon) && critical > 0 && std::isfinite(critical)))
        throw std::invalid_argument("epsilon and critical value must be finite and positive");
    const auto limits = validate_budget(method, budget, bounds);
    const auto pilot = sampling_plan(method, budget.pilot, bounds);
    design_variance(pilot, variances); // validates shape, sign and finiteness
    double v = 0;
    for (std::size_t h = 0; h < variances.size(); ++h)
        v += pilot.strata[h].probability * variances[h];
    const auto width = [&](int n) {
        return critical * std::sqrt(design_variance(sampling_plan(method,n,bounds), variances));
    };
    Decision d;
    d.zero = v == 0;
    const double ratio = critical * std::sqrt(v) / epsilon;
    const int calls = method == Sampling::Antithetic ? 2 : 1;
    d.approximate = calls * std::ceil(ratio * ratio);
    d.requested = d.approximate;
    if (method == Sampling::Stratified && !d.zero) {
        // Nested allocations only add observations. Width is nonincreasing even
        // when adjacent sizes allocate their new observation to different strata.
        int lo = 2*static_cast<int>(pilot.strata.size());
        const int ceiling = std::max(limits.high, 100000);
        int hi = std::max(lo, static_cast<int>(std::min(d.approximate, double(limits.high))));
        while (width(hi) > epsilon && hi < ceiling)
            hi = hi > ceiling/2 ? ceiling : 2*hi;
        if (width(hi) > epsilon) {
            d.lower_bound = true;
            d.requested = double(hi)+1;
        } else {
            while (lo < hi) {
                const int mid = lo + (hi-lo)/2;
                if (width(mid) <= epsilon) hi = mid;
                else lo = mid+1;
            }
            d.requested = lo;
        }
    }
    if (!std::isfinite(d.requested)) {
        d.lower_bound = true;
        d.requested = double(limits.high)+calls;
    }
    d.limited = d.requested > limits.high;
    d.main = d.limited ? limits.high : std::max(limits.low, static_cast<int>(d.requested));
    d.predicted = width(d.main);
    return d;
}

bool achieved(const Estimate& estimate, double critical, double epsilon) {
    return estimate.complete && std::isfinite(estimate.se) && critical*estimate.se <= epsilon;
}

Seeds seeds(int master, int rep, int method, Phase phase, int stride) {
    if (master <= 0 || rep < 0 || method < 0 || method >= 3 || stride <= 0)
        throw std::invalid_argument("invalid stream parameters");
    const auto stream = 4ULL*(3ULL*rep+method) + static_cast<unsigned>(phase);
    if (stream >= (1ULL<<32)/stride) throw std::invalid_argument("seed range exhausted");
    const auto base = std::uint64_t(master) << 32;
    return {base | (1ULL<<63) | stream, base + stream*stride};
}
} // namespace hpc::adaptive
