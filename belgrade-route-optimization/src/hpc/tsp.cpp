#include "tsp.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace hpc {
namespace {

Route make_route(const ItineraryProblem& problem, const std::vector<std::size_t>& order) {
    Route route{problem.start};
    route.insert(route.end(), order.begin(), order.end());
    route.push_back(problem.end);
    return route;
}

} // namespace

void require_valid_problem(const ItineraryProblem& problem) {
    auto sorted = problem.stops;
    std::sort(sorted.begin(), sorted.end());
    if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end())
        throw std::invalid_argument("a stop is listed more than once");
    if (std::binary_search(sorted.begin(), sorted.end(), problem.start)
        || std::binary_search(sorted.begin(), sorted.end(), problem.end))
        throw std::invalid_argument("the start and the end cannot also be stops");
}

bool is_valid_route(const ItineraryProblem& problem, const Route& route) {
    return route.size() == problem.stops.size() + 2
           && route.front() == problem.start && route.back() == problem.end
           && std::is_permutation(route.begin() + 1, route.end() - 1,
                                  problem.stops.begin(), problem.stops.end());
}

SearchResult baseline_route(const ItineraryProblem& problem, const RouteCost& cost) {
    require_valid_problem(problem);
    SearchResult result;
    result.route = make_route(problem, problem.stops);
    result.cost = cost(result.route);
    result.evaluations = 1;
    return result;
}

SearchResult exact_search(const ItineraryProblem& problem, const RouteCost& cost,
                          std::size_t max_stops) {
    require_valid_problem(problem);
    if (problem.stops.size() > max_stops)
        throw std::invalid_argument("exact search is limited to " + std::to_string(max_stops)
                                    + " stops, got " + std::to_string(problem.stops.size()));

    auto order = problem.stops;
    std::sort(order.begin(), order.end());
    SearchResult best;
    best.route = make_route(problem, problem.stops);
    Route candidate = best.route;
    do {
        std::copy(order.begin(), order.end(), candidate.begin() + 1);
        const double value = cost(candidate);
        ++best.evaluations;
        if (value < best.cost) {
            best.cost = value;
            best.route = candidate;
        }
    } while (std::next_permutation(order.begin(), order.end()));
    return best;
}

SearchResult nearest_neighbor(const ItineraryProblem& problem, const RouteCost& cost) {
    require_valid_problem(problem);
    SearchResult result;
    Route path{problem.start};
    auto remaining = problem.stops;
    while (!remaining.empty()) {
        auto best = remaining.end();
        double best_cost = kInfeasible;
        path.push_back(problem.start); // placeholder for the candidate stop
        for (auto stop = remaining.begin(); stop != remaining.end(); ++stop) {
            path.back() = *stop;
            const double value = cost(path);
            ++result.evaluations;
            if (value < best_cost) {
                best_cost = value;
                best = stop;
            }
        }
        if (best == remaining.end()) { // dead end: nothing left is reachable
            path.pop_back();
            path.insert(path.end(), remaining.begin(), remaining.end());
            break;
        }
        path.back() = *best;
        remaining.erase(best);
    }
    path.push_back(problem.end);
    result.route = std::move(path);
    result.cost = cost(result.route);
    ++result.evaluations;
    return result;
}

SearchResult two_opt(const ItineraryProblem& problem, const Route& initial, const RouteCost& cost) {
    require_valid_problem(problem);
    if (!is_valid_route(problem, initial))
        throw std::invalid_argument("2-opt needs a complete route with the fixed start and end");

    SearchResult result;
    result.route = initial;
    result.cost = cost(initial);
    result.evaluations = 1;
    constexpr double tolerance = 1e-9; // ignore rounding noise, so the loop always ends
    bool improved = true;
    while (improved) {
        improved = false;
        // Positions 0 and size-1 hold the fixed start and end.
        for (std::size_t i = 1; i + 2 < result.route.size(); ++i) {
            for (std::size_t j = i + 1; j + 1 < result.route.size(); ++j) {
                Route candidate = result.route;
                std::reverse(candidate.begin() + static_cast<std::ptrdiff_t>(i),
                             candidate.begin() + static_cast<std::ptrdiff_t>(j) + 1);
                const double value = cost(candidate);
                ++result.evaluations;
                if (value < result.cost - tolerance) {
                    result.route = std::move(candidate);
                    result.cost = value;
                    improved = true;
                }
            }
        }
    }
    return result;
}

} // namespace hpc
