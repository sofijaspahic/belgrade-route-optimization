#pragma once

#include <cstddef>
#include <functional>
#include <limits>
#include <vector>

namespace hpc {

// Directed weighted graph view of an itinerary: nodes are attraction indices,
// the weight of an edge (a, b) is the travel cost from a to b and may differ
// from the weight of (b, a).
using Route = std::vector<std::size_t>;

// Cost of a whole path through the graph. It is also called on partial paths
// (by nearest_neighbor). An impossible path costs +infinity, never zero.
using RouteCost = std::function<double(const Route&)>;

inline constexpr double kInfeasible = std::numeric_limits<double>::infinity();

// Fixed first and last node; every stop in between is visited exactly once.
// start == end describes a round trip.
struct ItineraryProblem {
    std::size_t start = 0;
    std::size_t end = 0;
    std::vector<std::size_t> stops; // in the predefined (baseline) order
};

struct SearchResult {
    Route route;               // always a complete, valid visiting order
    double cost = kInfeasible; // +infinity when the route cannot be walked
    std::size_t evaluations = 0;
    bool feasible() const { return cost < kInfeasible; }
};

// Throws when a stop repeats or is also the start or the end.
void require_valid_problem(const ItineraryProblem& problem);
// True when the route keeps both ends and visits every stop exactly once.
bool is_valid_route(const ItineraryProblem& problem, const Route& route);

// The predefined order, unchanged.
SearchResult baseline_route(const ItineraryProblem& problem, const RouteCost& cost);

// Tries all n! orders of the stops. Optimal, but only usable for small n, so
// more than max_stops stops are rejected. Equal costs keep the first order in
// lexicographic order of node indices.
SearchResult exact_search(const ItineraryProblem& problem, const RouteCost& cost,
                          std::size_t max_stops = 10);

// Repeatedly appends the stop that gives the cheapest path so far. If no
// remaining stop is reachable, the rest is appended in the predefined order and
// the result is infeasible.
SearchResult nearest_neighbor(const ItineraryProblem& problem, const RouteCost& cost);

// Reverses parts of the route while that lowers its cost. The complete path is
// evaluated again after each reversal, because the legs inside the reversed part
// are walked in the opposite direction and the costs are directed.
SearchResult two_opt(const ItineraryProblem& problem, const Route& initial, const RouteCost& cost);

} // namespace hpc
