#pragma once

#include "stochastic_objective.hpp"
#include "tsp.hpp"

#include <string>
#include <vector>

namespace hpc {

// Travel times between the same attractions in several Monte Carlo scenarios.
// times[s][a][b] is the time from places[a] to places[b] in scenario s;
// +infinity marks a missing connection.
struct ScenarioSet {
    std::vector<std::string> places;
    std::vector<TravelTimeMatrix> times;

    std::size_t index_of(const std::string& place) const; // throws when unknown
};

// Reads one CSV per scenario in the format written by `crowdless matrix`
// (columns from_name, to_name, found and time_column). Every file must list the
// same attractions in the same order. Rows with found=0 become +infinity.
ScenarioSet load_scenarios(const std::vector<std::string>& paths,
                           const std::string& time_column = "estimated_s");

ItineraryProblem make_problem(const ScenarioSet& scenarios, const std::string& start,
                              const std::vector<std::string>& stops, const std::string& end);

struct RouteScore {
    double objective = kInfeasible; // E[T] + lambda * (SD or CVaR95)
    double mean = kInfeasible;
    double standard_deviation = kInfeasible;
    bool feasible() const { return objective < kInfeasible; }
};

// Adds up all legs inside each scenario first and only then takes the mean and
// the standard deviation of the totals, so correlated legs are handled
// correctly. As in summarize_risk, SD describes the given scenarios (division
// by N). A route that is impossible in any scenario is infeasible.
RouteScore score_route(const Route& route, const std::vector<TravelTimeMatrix>& scenarios,
                       double lambda, RiskCriterion criterion = RiskCriterion::SD,
                       const std::vector<double>& weights = {});

struct OptimizationResult {
    std::string method; // baseline, exact, nearest_neighbor or two_opt
    double lambda = 0;
    Route route;
    RouteScore score;
    std::size_t evaluations = 0;
    double seconds = 0; // median over the timing repetitions
};

struct OptimizerOptions {
    std::size_t exact_max_stops = 9; // the exact method is skipped above this
    int timing_repetitions = 5;
    RiskCriterion criterion = RiskCriterion::SD; // preserve existing experiments
    std::vector<double> weights; // in matrix order, empty for equal masses
};

// Runs all methods on one problem. 2-opt starts from the nearest-neighbor route
// and its time includes building that route.
std::vector<OptimizationResult> optimize_route(const ItineraryProblem& problem,
                                               const std::vector<TravelTimeMatrix>& scenarios,
                                               double lambda, const OptimizerOptions& options = {});

} // namespace hpc
