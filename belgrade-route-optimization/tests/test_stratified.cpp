#include "stratified.hpp"
#include "optimizer.hpp"
#include <cmath>
#include <iostream>
#include <numeric>
#include <stdexcept>

namespace {
using namespace hpc;
const std::vector<double> bounds{0, 0.25, 0.75, 1};

void check(bool ok, const char* label) {
    if (!ok) throw std::runtime_error(label);
}
void near(double actual, double expected, const char* label, double eps = 1e-10) {
    check(std::isfinite(actual) && std::abs(actual-expected) <= eps, label);
}
template<class F> void rejects(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid design accepted");
}

void allocation() {
    const auto method = Sampling::Stratified;
    const auto full = sampling_plan(method, 280, bounds);
    const auto all = draw_block(full, 73, 901);
    const auto original = plain_scenarios(280, 73, 901);
    int offset = 0;
    for (int n : {6, 7, 8, 12, 20, 28, 50, 100, 200, 280}) {
        const auto p = sampling_plan(method, n, bounds);
        const auto block = draw_block(p, 73, 901, offset);
        std::vector<double> masses(3);
        for (int i = 0; i < n; ++i) {
            const auto h = p.membership[i];
            const auto& s = p.strata[h];
            check(s.count >= 2 && s.lower == bounds[h] && s.upper == bounds[h+1], "stratum coverage");
            check(h == full.membership[i] && p.weights[i] > 0, "nested plan");
            masses[h] += p.weights[i];
            const auto& u = all[i].uniforms;
            check(u[0] >= s.lower && u[0] < s.upper, "latent coordinate");
            check(make_inputs(u, bg::BelgradeConfig{}, ScenarioModel{}).level == h, "wrong demand level");
            for (std::size_t k = 1; k < kDimensions; ++k)
                check(u[k] == original[i].uniforms[k], "other coordinates changed");
            if (i >= offset) {
                const auto& x = block[i-offset];
                check(x.uniforms == u && x.id == i && x.simulator_seed == original[i].simulator_seed,
                      "chunking changed draws");
            }
            if (n == 280) near(p.weights[i], 1./280, "equal weights");
        }
        near(std::accumulate(p.weights.begin(), p.weights.end(), 0.), 1, "total weight");
        for (int h = 0; h < 3; ++h) {
            near(masses[h], bounds[h+1]-bounds[h], "stratum mass");
            check(std::abs(n*p.strata[h].probability-p.strata[h].count) <= 1, "allocation");
            if (n == 280) check(p.strata[h].count == (h == 1 ? 140 : 70), "280 allocation");
        }
        offset = n;
    }
    check(sampling_plan(method, 10, {0,.2,.5,1}).strata[2].count == 5, "configurable strata");
    auto small = sampling_plan(method, 3, bounds, false);
    check(sampling_plan(method, 4, bounds, false).strata[1].count == 2, "small proportional sample");
    auto x = estimate_sample(small, {1,2,3}, 2);
    near(x.risk.mean, 2, "singletons");
    check(std::isnan(x.se) && std::isnan(x.estimator_variance), "singleton uncertainty");
    rejects([&]{ sampling_plan(method, 2, bounds, false); });
    rejects([&]{ sampling_plan(method, 5, bounds); });
    rejects([&]{ sampling_plan(method, 6, {0,.7,.6,1}); });
    rejects([&]{ sampling_plan(method, 6, {0,.5,.5,1}); });
    rejects([&]{ sampling_plan(method, 6, {.1,.3,1}); });
    rejects([&]{ sampling_plan(method, 6, {0,.3,.9}); });
    rejects([&]{ sampling_plan(Sampling::Antithetic, 7, {}); });
}

void estimates() {
    const auto plan = sampling_plan(Sampling::Stratified, 6, bounds);
    const auto x = estimate_sample(plan, {10,30,50,20,40,60}, 25);
    for (int h = 0; h < 3; ++h) {
        near(x.within[h].mean, 15 + 20*h, "stratum mean");
        near(x.within[h].variance(), 50, "stratum variance");
    }
    near(x.risk.mean, 35, "stratified mean");
    near(x.risk.variance, 225, "duration variance");
    near(x.estimator_variance, 9.375, "estimator variance");
    near(x.se, std::sqrt(9.375), "stratified SE");
    near(x.low, 35-1.96*x.se, "lower bound");
    near(x.high, 35+1.96*x.se, "upper bound");
    const auto risk = summarize_risk({10,20,30,100}, 25, {.50,.30,.17,.03});
    near(risk.mean, 19.1, "weighted mean");
    near(risk.deadline_probability, .20, "weighted probability");
    near(risk.expected_excess, 3.1, "unconditional excess");
    near(risk.var95, 30, "weighted VaR");
    near(risk.cvar95, 72, "fractional CVaR");

    std::vector<ScenarioResult> results(6);
    for (int i = 0; i < 6; ++i) {
        auto& r = results[i];
        r.id = i;
        r.tourists = r.completed_tourists = 2;
        r.records.resize(2);
        r.records[0].completed = r.records[1].completed = true;
        r.records[0].travel_seconds = 10;
        r.records[1].travel_seconds = 40;
        r.tourist_travel_seconds = 25;
    }
    const auto complete = estimate_tours(plan, results, 25);
    near(complete.risk.deadline_probability, 0, "scenario deadline");
    near(complete.individual_late, .5, "tourist deadline");
    results[1].records[0].completed = false;
    --results[1].completed_tourists;
    auto censored = estimate_tours(plan, results, 25);
    near(censored.incomplete, .25, "incomplete scenarios");
    near(censored.individual_incomplete, .125, "incomplete tourists");
    check(!censored.complete && std::isnan(censored.risk.mean) && std::isnan(censored.risk.cvar95) &&
          std::isnan(censored.individual_late), "censored estimates");
}

void regression() {
    auto p = sampling_plan(Sampling::Plain, 4, {});
    auto q = sampling_plan(Sampling::Antithetic, 4, {});
    const auto plain = draw_block(p, 5, 200);
    const auto pairs = draw_block(q, 5, 200);
    for (int i : {0,2}) {
        check(plain[i].uniforms == pairs[i].uniforms && pairs[i].simulator_seed != pairs[i+1].simulator_seed,
              "pair regression");
        for (std::size_t j = 0; j < kDimensions; ++j)
            near(pairs[i].uniforms[j]+pairs[i+1].uniforms[j], 1, "pair complement");
    }
    near(estimate_sample(p, {1,3,4,6}, 2).estimator_variance, 13./12, "plain variance");
    near(estimate_sample(q, {1,3,4,6}, 2).estimator_variance, 2.25, "variance of two pair means");
    std::vector<TravelTimeMatrix> matrices(2, TravelTimeMatrix(4, std::vector<double>(4)));
    matrices[0][0][1] = 1;
    matrices[1][0][1] = 11;
    matrices[0][0][2] = matrices[1][0][2] = 4;
    const ItineraryProblem problem{0,3,{1,2}};
    check(optimize_route(problem, matrices, 0).at(1).route == Route{0,2,1,3}, "legacy optimum");
    for (auto criterion : {RiskCriterion::SD, RiskCriterion::CVaR95}) {
        OptimizerOptions o;
        o.criterion = criterion;
        o.weights = {.9,.1};
        const auto solutions = optimize_route(problem, matrices, .1, o);
        check(solutions.at(1).route == Route{0,1,2,3}, "weighted optimum");
        for (const auto& s : solutions)
            near(s.score.objective, evaluate_route(s.route, matrices, 5, .1, o.weights, criterion).objective,
                 "weighted objective");
    }
}

// Exact second and fourth central moments of a weighted sum of independent U^2.
// E[U^(2k)|a,b] = (b^(2k+1)-a^(2k+1))/((2k+1)(b-a)).
void analytic(Sampling method, int first_seed) {
    constexpr int reps = 1200, n = 20;
    const auto plan = sampling_plan(method, n, bounds);
    double variance = 0, fourth_cumulant = 0;
    for (const auto& s : plan.strata) {
        auto raw = [&](int k) {
            const int p = 2*k+1;
            return (std::pow(s.upper,p)-std::pow(s.lower,p))/(p*s.probability);
        };
        const double m = raw(1), v = raw(2)-m*m;
        const double fourth = raw(4)-4*m*raw(3)+6*m*m*raw(2)-3*std::pow(m,4);
        const double w = s.probability/s.count;
        variance += s.count*w*w*v;
        fourth_cumulant += s.count*std::pow(w,4)*(fourth-3*v*v);
    }
    Moments means, estimated;
    for (int rep = 0; rep < reps; ++rep) {
        std::vector<double> times;
        for (const auto& s : draw_block(plan, first_seed+rep, rep*n)) {
            const double u = s.uniforms[kDemandLevel];
            times.push_back(u*u);
        }
        const auto x = estimate_sample(plan, times, 1);
        means.add(x.risk.mean);
        estimated.add(x.estimator_variance);
    }
    const double fourth = fourth_cumulant + 3*variance*variance;
    const double var_s2 = (fourth - (reps-3.)/(reps-1.)*variance*variance)/reps;
    std::cout << (method == Sampling::Plain ? "plain" : "stratified") << " mean=" << means.mean
              << " empirical=" << means.variance() << " theory=" << variance
              << " mean_estimated=" << estimated.mean << '\n';
    near(means.mean, 1./3, "U^2 mean", 5*std::sqrt(variance/reps));
    near(means.variance(), variance, "U^2 replication variance", 5*std::sqrt(var_s2));
    near(estimated.mean, variance, "U^2 mean variance estimate", 5*std::sqrt(estimated.variance()/reps));
    if (method == Sampling::Stratified)
        check(means.variance() < 4./(45*n) - 5*std::sqrt(var_s2), "U^2 variance reduction");
}
} // namespace

int main() {
    try {
        allocation();
        estimates();
        regression();
        analytic(Sampling::Plain, 81000);
        analytic(Sampling::Stratified, 91000);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
