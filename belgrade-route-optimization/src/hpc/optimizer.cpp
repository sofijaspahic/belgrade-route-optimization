#include "optimizer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace hpc {
namespace {

// Attraction names never contain commas (`crowdless matrix` splits its catalog
// on commas), so quoted cells are not needed.
std::vector<std::string> split_csv(std::string line) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::vector<std::string> cells;
    std::stringstream row(line);
    for (std::string cell; std::getline(row, cell, ',');) cells.push_back(cell);
    return cells;
}

std::size_t find_or_add(std::vector<std::string>& places, const std::string& name) {
    const auto found = std::find(places.begin(), places.end(), name);
    if (found != places.end()) return static_cast<std::size_t>(found - places.begin());
    places.push_back(name);
    return places.size() - 1;
}

double parse_time(const std::string& text, const std::string& path) {
    std::size_t used = 0;
    double value = -1;
    try {
        value = std::stod(text, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (used == 0 || used != text.size() || !std::isfinite(value) || value < 0)
        throw std::runtime_error("invalid travel time '" + text + "' in " + path);
    return value;
}

struct Leg {
    std::size_t from, to;
    double time;
};

std::pair<std::vector<std::string>, TravelTimeMatrix> load_matrix(const std::string& path,
                                                                 const std::string& time_column) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open " + path);
    std::string line;
    std::getline(input, line);
    const auto header = split_csv(line);
    const auto column = [&](const std::string& name) {
        const auto found = std::find(header.begin(), header.end(), name);
        if (found == header.end())
            throw std::runtime_error("column " + name + " is missing in " + path);
        return static_cast<std::size_t>(found - header.begin());
    };
    const auto from = column("from_name"), to = column("to_name");
    const auto found = column("found"), time = column(time_column);

    std::vector<std::string> places;
    std::vector<Leg> legs;
    while (std::getline(input, line)) {
        const auto cells = split_csv(line);
        if (cells.empty()) continue;
        if (cells.size() != header.size())
            throw std::runtime_error("incomplete row in " + path);
        const auto a = find_or_add(places, cells[from]);
        const auto b = find_or_add(places, cells[to]);
        if (cells[found] != "0" && cells[found] != "1")
            throw std::runtime_error("found must be 0 or 1 in " + path);
        // The time of an unreachable pair is written as 0 and must not be used.
        legs.push_back({a, b, cells[found] == "1" ? parse_time(cells[time], path) : kInfeasible});
    }

    // Pairs without a row stay unreachable; staying in place costs nothing.
    const auto n = places.size();
    if (n < 2) throw std::runtime_error("no attraction pairs in " + path);
    TravelTimeMatrix matrix(n, std::vector<double>(n, kInfeasible));
    for (std::size_t i = 0; i < n; ++i) matrix[i][i] = 0;
    for (const auto& leg : legs) matrix[leg.from][leg.to] = leg.time;
    return {std::move(places), std::move(matrix)};
}

} // namespace

std::size_t ScenarioSet::index_of(const std::string& place) const {
    const auto found = std::find(places.begin(), places.end(), place);
    if (found == places.end())
        throw std::invalid_argument("attraction '" + place + "' is not in the matrix");
    return static_cast<std::size_t>(found - places.begin());
}

ScenarioSet load_scenarios(const std::vector<std::string>& paths, const std::string& time_column) {
    if (paths.empty()) throw std::invalid_argument("expected at least one scenario matrix");
    ScenarioSet result;
    for (const auto& path : paths) {
        auto [places, matrix] = load_matrix(path, time_column);
        if (result.places.empty()) result.places = std::move(places);
        else if (places != result.places)
            throw std::runtime_error("attractions or their order differ in " + path);
        result.times.push_back(std::move(matrix));
    }
    return result;
}

ItineraryProblem make_problem(const ScenarioSet& scenarios, const std::string& start,
                              const std::vector<std::string>& stops, const std::string& end) {
    ItineraryProblem problem;
    problem.start = scenarios.index_of(start);
    problem.end = scenarios.index_of(end);
    for (const auto& stop : stops) problem.stops.push_back(scenarios.index_of(stop));
    require_valid_problem(problem);
    return problem;
}

RouteScore score_route(const Route& route, const std::vector<TravelTimeMatrix>& scenarios,
                       double lambda, RiskCriterion criterion, const std::vector<double>& weights) {
    if (route.size() < 2) throw std::invalid_argument("expected at least one leg");
    if (scenarios.empty()) throw std::invalid_argument("expected at least one scenario");
    if (!std::isfinite(lambda) || lambda < 0)
        throw std::invalid_argument("lambda must be finite and nonnegative");

    // Welford's update of the mean and of the sum of squared deviations.
    double mean = 0, sum_squared = 0, count = 0;
    std::vector<double> totals;
    const bool use_distribution = criterion == RiskCriterion::CVaR95 || !weights.empty();
    if (use_distribution) totals.reserve(scenarios.size());
    for (const auto& matrix : scenarios) {
        double total = 0;
        for (std::size_t i = 1; i < route.size(); ++i) {
            const double leg = matrix.at(route[i - 1]).at(route[i]);
            if (!(leg >= 0)) throw std::invalid_argument("invalid travel time");
            total += leg;
        }
        if (total == kInfeasible) return {};
        if (use_distribution) {
            totals.push_back(total);
            continue;
        }
        const double delta = total - mean;
        mean += delta / ++count;
        sum_squared += delta * (total - mean);
    }
    // Search only needs the totals. Compute leg covariance once for the final route.
    RiskMetrics risk;
    if (use_distribution) risk = summarize_risk(totals, 0, weights);
    else {
        risk.mean = mean;
        risk.variance = sum_squared / count;
    }
    RouteScore score;
    score.mean = risk.mean;
    score.standard_deviation = std::sqrt(risk.variance);
    score.objective = route_objective(risk, lambda, criterion);
    return score;
}

std::vector<OptimizationResult> optimize_route(const ItineraryProblem& problem,
                                               const std::vector<TravelTimeMatrix>& scenarios,
                                               double lambda, const OptimizerOptions& options) {
    if (options.timing_repetitions < 1)
        throw std::invalid_argument("timing_repetitions must be positive");
    const RouteCost cost = [&](const Route& route) {
        return score_route(route, scenarios, lambda, options.criterion, options.weights).objective;
    };

    std::vector<OptimizationResult> results;
    const auto run = [&](const std::string& method, const std::function<SearchResult()>& search) {
        SearchResult found;
        std::vector<double> seconds;
        for (int i = 0; i < options.timing_repetitions; ++i) {
            const auto start = std::chrono::steady_clock::now();
            found = search();
            seconds.push_back(std::chrono::duration<double>(
                std::chrono::steady_clock::now() - start).count());
        }
        std::sort(seconds.begin(), seconds.end());
        if (!is_valid_route(problem, found.route))
            throw std::logic_error(method + " returned an invalid route");
        OptimizationResult result;
        result.method = method;
        result.lambda = lambda;
        result.route = found.route;
        result.score = score_route(found.route, scenarios, lambda, options.criterion, options.weights);
        result.evaluations = found.evaluations;
        result.seconds = seconds[seconds.size() / 2];
        results.push_back(std::move(result));
    };

    run("baseline", [&] { return baseline_route(problem, cost); });
    if (problem.stops.size() <= options.exact_max_stops)
        run("exact", [&] { return exact_search(problem, cost, options.exact_max_stops); });
    run("nearest_neighbor", [&] { return nearest_neighbor(problem, cost); });
    run("two_opt", [&] {
        const auto initial = nearest_neighbor(problem, cost);
        auto improved = two_opt(problem, initial.route, cost);
        improved.evaluations += initial.evaluations;
        return improved;
    });
    return results;
}

} // namespace hpc
