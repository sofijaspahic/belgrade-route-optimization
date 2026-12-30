#include "stochastic_objective.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace hpc {

RiskCriterion parse_criterion(const std::string& value) {
    if (value == "sd") return RiskCriterion::SD;
    if (value == "cvar95") return RiskCriterion::CVaR95;
    throw std::invalid_argument("monte_carlo.criterion must be sd or cvar95");
}

double route_objective(const RiskMetrics& risk, double lambda, RiskCriterion criterion) {
    if (!std::isfinite(lambda) || lambda < 0)
        throw std::invalid_argument("lambda must be finite and nonnegative");
    return risk.mean + lambda * (criterion == RiskCriterion::SD ? std::sqrt(risk.variance) : risk.cvar95);
}

RouteEvaluation evaluate_route(const std::vector<std::size_t>& order,
                               const std::vector<TravelTimeMatrix>& scenarios,
                               double deadline, double lambda,
                               const std::vector<double>& weights, RiskCriterion criterion) {
    if (order.size() < 2 || scenarios.empty())
        throw std::invalid_argument("expected a route with at least one leg and at least one scenario");
    if (!std::isfinite(lambda) || lambda < 0)
        throw std::invalid_argument("lambda must be finite and nonnegative");

    const auto places = scenarios.front().size();
    for (auto stop : order)
        if (stop >= places) throw std::invalid_argument("route attraction index is outside the matrix");

    RouteEvaluation result;
    std::vector<std::vector<double>> legs_by_scenario;
    for (const auto& matrix : scenarios) {
        if (matrix.size() != places)
            throw std::invalid_argument("scenario matrices must have the same dimensions");
        for (const auto& row : matrix)
            if (row.size() != places) throw std::invalid_argument("scenario matrices must be square");

        double total = 0;
        std::vector<double> legs;
        for (std::size_t i = 1; i < order.size(); ++i) {
            const double time = matrix[order[i - 1]][order[i]];
            if (!std::isfinite(time) || time < 0)
                throw std::invalid_argument("route contains an invalid travel time");
            legs.push_back(time);
            total += time;
        }
        result.scenario_totals.push_back(total);
        legs_by_scenario.push_back(std::move(legs));
    }
    result.risk = summarize_risk(result.scenario_totals, deadline, weights);
    result.covariance = leg_covariance(legs_by_scenario, weights);
    result.objective = route_objective(result.risk, lambda, criterion);
    return result;
}

} // namespace hpc
