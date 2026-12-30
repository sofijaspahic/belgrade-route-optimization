#pragma once

#include "risk_metrics.hpp"
#include <cstddef>
#include <string>

namespace hpc {

using TravelTimeMatrix = std::vector<std::vector<double>>;

enum class RiskCriterion { SD, CVaR95 };
RiskCriterion parse_criterion(const std::string& value);
double route_objective(const RiskMetrics& risk, double lambda, RiskCriterion criterion);

struct RouteEvaluation {
    std::vector<double> scenario_totals;
    RiskMetrics risk;
    std::vector<std::vector<double>> covariance;
    double objective = 0;
};

// Use a consistent attraction index across all matrices. Costs and deadline must
// use the same time unit. Each matrix represents a complete scenario.
RouteEvaluation evaluate_route(const std::vector<std::size_t>& order,
                               const std::vector<TravelTimeMatrix>& scenarios,
                               double deadline, double lambda,
                               const std::vector<double>& weights = {},
                               RiskCriterion criterion = RiskCriterion::CVaR95);

} // namespace hpc
