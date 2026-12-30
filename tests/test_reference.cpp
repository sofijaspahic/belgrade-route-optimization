#include "monte_carlo.hpp"
#include "scenario_generator.hpp"
#include "parallel_runner.hpp"
#include "statistics.hpp"
#include "travel_forecast.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

int main() {
    const bg::SpeedDistribution speed{1.0, 0.5, 0.5, 2.0};
    const auto forecast = hpc::forecast(100, 10, 20, 110, speed);
    if (forecast.travel_s != 110 || forecast.p_late_travel != 0.5 ||
        forecast.p_late_with_visits <= forecast.p_late_travel) return 4;
    if (hpc::forecast(100, 10, 20, 60, speed).p_late_travel >= 1 ||
        hpc::forecast(100, 10, 20, 210, speed).p_late_travel != 0 ||
        hpc::forecast(100, 10, 20, 59, speed).p_late_travel != 1) return 5;
    const bg::SpeedDistribution fixed{1, 0, 0.5, 2};
    if (hpc::forecast(100, 10, 20, 110, fixed).p_late_travel != 0 ||
        hpc::forecast(100, 10, 20, 110, fixed).p_late_with_visits != 1) return 6;
    bg::BelgradeConfig base;
    base.arrival_rates_per_minute = {10, 5, 20, 1};
    const hpc::UniformInputs low{0, .5, .5, .5, .5, .5, .5};
    const hpc::UniformInputs high{1, .5, .5, .5, .5, .5, .5};
    const auto a = hpc::generate_scenario(base, 1, low, 7);
    const auto b = hpc::generate_scenario(base, 2, high, 7);
    if (a.config.arrival_rates_per_minute[2] != 13 || b.config.arrival_rates_per_minute[2] != 32
        || a.config.seed != b.config.seed) return 1;
    const auto batch = hpc::generate_batch(base, 8, 99, 100);
    const auto again = hpc::generate_batch(base, 8, 99, 100);
    std::vector<double> values(8);
    hpc::run_batch(8, 2, [&](int i) {
        if (batch[i].inputs != again[i].inputs || batch[i].config.seed != 100 + i)
            throw std::runtime_error("seed mismatch");
        values[i] = i + 1;
    });
    const auto s = hpc::describe(values);
    if (s.mean != 4.5 || s.median != 4.5 || s.sample_variance != 6
        || std::abs(s.p95 - 7.65) > 1e-10) return 2;
    std::vector<hpc::ScenarioResult> results(2);
    results[0].observed_delays = {{5, {10, 1}}, {6, {4, 2}}};
    results[1].observed_delays = {{5, {2, 3}}};
    const auto pooled = hpc::pool_delays(results);
    if (pooled.size() != 2 || pooled.at(5).samples != 4 || pooled.at(5).mean_delay_seconds != 4
        || pooled.at(6).mean_delay_seconds != 4) return 7;
    try {
        hpc::run_batch(4, 2, [](int i) { if (i == 3) throw std::runtime_error("worker failed"); });
    } catch (const std::runtime_error&) {
        return 0;
    }
    return 3;
}
