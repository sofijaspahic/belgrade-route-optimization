#include "stratified.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace hpc {

SamplingPlan sampling_plan(Sampling method, int n, const std::vector<double>& boundaries,
                           bool require_variance) {
    SamplingPlan plan{method, {}, {}, {}};
    if (method == Sampling::Stratified) {
        if (boundaries.size() < 2 || boundaries.front() != 0 || boundaries.back() != 1)
            throw std::invalid_argument("stratum boundaries must cover [0,1]");
        for (std::size_t h = 1; h < boundaries.size(); ++h) {
            const double a = boundaries[h-1], b = boundaries[h];
            if (!(a < b)) throw std::invalid_argument("stratum boundaries must strictly increase");
            plan.strata.push_back({a, b, b-a});
        }
    } else plan.strata.push_back({0, 1, 1});

    const int k = static_cast<int>(plan.strata.size());
    const int units = method == Sampling::Antithetic ? 2 : k;
    if (n <= 0 || n / units < (require_variance ? 2 : 1))
        throw std::invalid_argument("insufficient observations per stratum or independent unit");
    if (method == Sampling::Antithetic && n % 2)
        throw std::invalid_argument("antithetic sampling requires complete pairs");

    // Reserve one observation per stratum, two for variance estimation.
    // Then give each new draw to the largest target deficit (ties by index).
    for (int i = 0; i < n; ++i) {
        std::size_t chosen = i % k;
        if (i / k >= (require_variance ? 2 : 1)) {
            double largest = -std::numeric_limits<double>::infinity();
            for (std::size_t h = 0; h < plan.strata.size(); ++h) {
                const auto& s = plan.strata[h];
                const double deficit = (i + 1) * s.probability - s.count;
                if (deficit > largest) {
                    largest = deficit;
                    chosen = h;
                }
            }
        }
        plan.membership.push_back(chosen);
        ++plan.strata[chosen].count;
    }
    for (auto h : plan.membership) {
        const auto& s = plan.strata[h];
        const double w = s.probability / s.count;
        if (!(w > 0)) throw std::invalid_argument("stratum weight underflow");
        plan.weights.push_back(w);
    }
    return plan;
}

std::vector<Scenario> draw_block(const SamplingPlan& plan, std::uint64_t input_seed,
                                 std::uint64_t first_seed, int offset) {
    const int n = static_cast<int>(plan.membership.size());
    if (offset < 0 || offset >= n || (plan.method == Sampling::Antithetic && offset % 2))
        throw std::invalid_argument("invalid sampling block or split pair");
    auto block = plain_scenarios(n - offset, input_seed, first_seed, offset);
    for (std::size_t i = 0; i < block.size(); ++i) {
        auto& u = block[i].uniforms;
        if (plan.method == Sampling::Antithetic && i % 2) {
            u = block[i-1].uniforms;
            for (auto& v : u) v = 1 - v;
        } else if (plan.method == Sampling::Stratified) {
            const auto& s = plan.strata[plan.membership[block[i].id]];
            // Guard against rounding to the next interval's lower endpoint.
            u[kDemandLevel] = std::min(s.lower + s.probability * u[kDemandLevel],
                                       std::nextafter(s.upper, s.lower));
        }
    }
    return block;
}

void Moments::add(double x) {
    if (!std::isfinite(x)) throw std::invalid_argument("nonfinite observation");
    const double delta = x - mean;
    mean += delta / ++n;
    m2 += delta * (x - mean);
}

double design_variance(const SamplingPlan& plan, const std::vector<double>& unit_variances) {
    if (unit_variances.size() != plan.strata.size() || unit_variances.empty())
        throw std::invalid_argument("expected a variance for every stratum");
    double variance = 0;
    for (std::size_t h = 0; h < plan.strata.size(); ++h) {
        const auto& s = plan.strata[h];
        const int units = plan.method == Sampling::Antithetic ? s.count/2 : s.count;
        if (units < 2 || !std::isfinite(unit_variances[h]) || unit_variances[h] < 0)
            throw std::invalid_argument("invalid unit count or variance");
        variance += s.probability * s.probability * unit_variances[h] / units;
    }
    return variance;
}

Estimate estimate_sample(const SamplingPlan& plan, const std::vector<double>& times, double deadline,
                         double critical) {
    if (times.size() != plan.membership.size()) throw std::invalid_argument("sample size mismatch");
    Estimate out;
    out.risk = summarize_risk(times, deadline, plan.weights);
    out.within.resize(plan.strata.size());
    if (plan.method == Sampling::Antithetic) {
        for (std::size_t i = 0; i < times.size(); i += 2)
            out.within[0].add(0.5 * times[i] + 0.5 * times[i+1]);
    } else {
        for (std::size_t i = 0; i < times.size(); ++i)
            out.within[plan.membership[i]].add(times[i]);
    }
    std::vector<double> variances;
    for (const auto& m : out.within) {
        if (m.n < 2) return out;
        variances.push_back(m.variance());
    }
    out.estimator_variance = design_variance(plan, variances);
    out.se = std::sqrt(out.estimator_variance);
    out.low = out.risk.mean - critical * out.se;
    out.high = out.risk.mean + critical * out.se;
    return out;
}

Estimate estimate_tours(const SamplingPlan& plan, const std::vector<ScenarioResult>& results, double deadline,
                        double critical) {
    if (results.size() != plan.membership.size()) throw std::invalid_argument("scenario count mismatch");
    std::vector<double> times;
    Estimate out;
    double late = 0;
    for (std::size_t i = 0; i < results.size(); ++i) {
        const auto& r = results[i];
        if (r.id != static_cast<int>(i) || r.tourists <= 0 || r.records.size() != static_cast<std::size_t>(r.tourists))
            throw std::invalid_argument("scenario order or tourist records missing");
        int finished = 0, delayed = 0;
        for (const auto& t : r.records) {
            if (!t.completed) continue;
            ++finished;
            delayed += t.travel_seconds > deadline;
        }
        if (finished != r.completed_tourists) throw std::logic_error("inconsistent completion count");
        const double w = plan.weights[i];
        if (finished != r.tourists) {
            out.complete = false;
            out.incomplete += w;
            out.individual_incomplete += w * (r.tourists - finished) / r.tourists;
        }
        late += w * delayed / r.tourists;
        times.push_back(r.tourist_travel_seconds);
    }
    if (!out.complete) {
        out.risk = {unavailable, unavailable, unavailable, unavailable, unavailable, unavailable};
        return out;
    }
    out = estimate_sample(plan, times, deadline, critical);
    out.individual_late = late;
    return out;
}

} // namespace hpc
