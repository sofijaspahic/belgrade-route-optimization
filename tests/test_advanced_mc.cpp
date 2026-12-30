#include "stochastic_objective.hpp"
#include "variance_reduction.hpp"
#include "travel_forecast.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void near(double actual, double expected, const char* label) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > 1e-9)
        throw std::runtime_error(std::string(label) + ": expected " + std::to_string(expected)
                                 + ", got " + std::to_string(actual));
}

void test_percentile_boundaries() {
    std::vector<double> times;
    for (int i = 1; i <= 280; ++i) times.push_back(i);
    for (const auto& weights : {std::vector<double>{}, std::vector<double>(280, 1.0 / 280)}) {
        const auto risk = hpc::summarize_risk(times, 266, weights);
        near(risk.var95, 266, "empirical 95th percentile");
        near(risk.cvar95, 273.5, "14 slowest observations");
        near(risk.deadline_probability, 0.05, "strict deadline");
    }
    const auto tied = hpc::summarize_risk({10, 20, 20, 50, 999}, 20, {90, 5, 3, 2, 0});
    near(tied.var95, 20, "weighted percentile with ties");
    near(tied.cvar95, 32, "partial mass at quantile");
    near(hpc::summarize_risk({10, 20}, 10, {94.999999, 5.000001}).var95, 20, "just below boundary");
}

void test_two_scenarios() {
    const std::vector<hpc::TravelTimeMatrix> matrices{
        {{0, 10, 0}, {0, 0, 20}, {0, 0, 0}},
        {{0, 20, 0}, {0, 0, 30}, {0, 0, 0}},
    };
    const auto route = hpc::evaluate_route({0, 1, 2}, matrices, 45, 0.5);
    near(route.scenario_totals.at(0), 30, "first total");
    near(route.scenario_totals.at(1), 50, "second total");
    near(route.risk.mean, 40, "mean");
    near(route.risk.deadline_probability, 0.5, "deadline probability");
    near(route.covariance[0][1], 25, "cross-leg covariance");
    near(route.risk.variance, 100, "variance");
    near(route.risk.variance, route.covariance[0][0] + route.covariance[1][1]
         + 2 * route.covariance[0][1], "variance identity");
    near(route.risk.var95, 50, "VaR");
    near(route.risk.cvar95, 50, "CVaR");
    near(route.objective, 65, "objective");

    const auto weighted = hpc::evaluate_route({0, 1, 2}, matrices, 30, 0, {3, 1});
    near(weighted.risk.mean, 35, "weighted mean");
    near(weighted.risk.deadline_probability, 0.25, "strict weighted deadline");
    near(weighted.risk.variance, 75, "weighted variance");
    near(weighted.covariance[0][1], 18.75, "weighted covariance");
}

void test_risk_changes_route_preference() {
    const std::vector<hpc::TravelTimeMatrix> matrices{
        {{0, 10, 20}, {0, 0, 10}, {0, 20, 0}},
        {{0, 50, 20}, {0, 0, 50}, {0, 20, 0}},
    };
    const std::vector<double> weights{98, 2};
    const auto risky = hpc::evaluate_route({0, 1, 2}, matrices, 60, 0, weights);
    const auto safer = hpc::evaluate_route({0, 2, 1}, matrices, 60, 0, weights);
    near(risky.risk.var95, 20, "weighted VaR at an atom");
    near(risky.risk.cvar95, 52, "weighted CVaR uses part of the VaR mass");
    near(risky.risk.deadline_probability, 0.02, "weighted probability");
    if (risky.objective >= safer.objective)
        throw std::runtime_error("risky route should win for lambda 0");

    const auto risky_2 = hpc::evaluate_route({0, 1, 2}, matrices, 60, 2, weights);
    const auto safer_2 = hpc::evaluate_route({0, 2, 1}, matrices, 60, 2, weights);
    if (safer_2.objective >= risky_2.objective)
        throw std::runtime_error("safer route should win for lambda 2");
}

void test_forecast() {
    const bg::SpeedDistribution speed{1.0, 0.5, 0.5, 2.0};
    const auto forecast = hpc::forecast(100, 10, 20, 110, speed);
    near(forecast.travel_s, 110, "travel at mean speed");
    near(forecast.p_late_travel, 0.5, "late at median speed");
    if (forecast.p_late_with_visits <= forecast.p_late_travel)
        throw std::runtime_error("visits should raise the probability of missing a deadline");
    near(hpc::forecast(100, 10, 20, 210, speed).p_late_travel, 0, "minimum speed");
    near(hpc::forecast(100, 10, 20, 59, speed).p_late_travel, 1, "maximum speed");
    const bg::SpeedDistribution fixed{1, 0, 0.5, 2};
    near(hpc::forecast(100, 10, 20, 110, fixed).p_late_travel, 0, "exact deadline");
    near(hpc::forecast(100, 10, 20, 110, fixed).p_late_with_visits, 1, "visit duration");
}

void test_antithetic_pairs() {
    std::mt19937_64 rng(42);
    int calls = 0;
    const auto linear = [&](double u) {
        ++calls;
        return u;
    };
    const auto paired = hpc::estimate_antithetic(rng, 200, linear);
    near(paired.mean, 0.5, "antithetic linear mean");
    near(paired.standard_error, 0, "standard error of pair averages");
    near(paired.pair_correlation, -1, "pair correlation");
    if (calls != 200 || paired.evaluations != 200)
        throw std::runtime_error("antithetic evaluation budget");

    calls = 0;
    const auto plain = hpc::estimate_plain(rng, 200, linear);
    if (calls != 200 || plain.evaluations != 200 || !(plain.standard_error > 0))
        throw std::runtime_error("plain evaluation budget and standard error");

    try {
        hpc::estimate_antithetic(rng, 5, linear);
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("an odd evaluation budget must be rejected");
}
} // namespace


int main() {
    try {
        test_forecast();
        test_percentile_boundaries();
        test_antithetic_pairs();
        test_two_scenarios();
        test_risk_changes_route_preference();
        std::cout << "Advanced Monte Carlo tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
