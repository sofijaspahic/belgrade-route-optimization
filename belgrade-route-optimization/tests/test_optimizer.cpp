#include "optimizer.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

namespace {

constexpr double inf = hpc::kInfeasible;

void check(bool condition, const std::string& label) {
    if (!condition) throw std::runtime_error(label);
}

void near(double actual, double expected, const std::string& label) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > 1e-9)
        throw std::runtime_error(label + ": expected " + std::to_string(expected)
                                 + ", got " + std::to_string(actual));
}

void throws(const std::function<void()>& action, const std::string& label) {
    try {
        action();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(label + " must be rejected");
}

hpc::RouteCost cost_of(const std::vector<hpc::TravelTimeMatrix>& scenarios, double lambda) {
    return [&scenarios, lambda](const hpc::Route& route) {
        return hpc::score_route(route, scenarios, lambda).objective;
    };
}

std::vector<hpc::TravelTimeMatrix> random_scenarios(std::mt19937_64& rng, std::size_t n, int count) {
    std::vector<hpc::TravelTimeMatrix> scenarios(static_cast<std::size_t>(count),
        hpc::TravelTimeMatrix(n, std::vector<double>(n, 0)));
    for (auto& matrix : scenarios)
        for (std::size_t a = 0; a < n; ++a)
            for (std::size_t b = 0; b < n; ++b)
                if (a != b) matrix[a][b] = 1 + static_cast<double>(rng() % 1000);
    return scenarios;
}

void test_objective_uses_scenario_totals() {
    // The two legs cancel out: the total is 40 in both scenarios, so SD is 0
    // although every single leg varies.
    const std::vector<hpc::TravelTimeMatrix> opposite{
        {{0, 10, 0}, {0, 0, 30}, {0, 0, 0}}, {{0, 30, 0}, {0, 0, 10}, {0, 0, 0}}};
    near(hpc::score_route({0, 1, 2}, opposite, 2).objective, 40, "legs that cancel out");

    const std::vector<hpc::TravelTimeMatrix> together{
        {{0, 10, 0}, {0, 0, 20}, {0, 0, 0}}, {{0, 20, 0}, {0, 0, 30}, {0, 0, 0}}};
    const auto score = hpc::score_route({0, 1, 2}, together, 0.5);
    near(score.mean, 40, "mean of totals");
    near(score.standard_deviation, 10, "SD of totals");
    near(score.objective, 45, "J = E + lambda * SD");

    std::mt19937_64 rng(5);
    const auto scenarios = random_scenarios(rng, 5, 40);
    const hpc::Route route{0, 3, 1, 2, 4};
    const auto ours = hpc::score_route(route, scenarios, 1);
    const auto risk = hpc::evaluate_route(route, scenarios, 1000, 0).risk;
    near(ours.mean, risk.mean, "mean agrees with risk_metrics");
    near(ours.standard_deviation, std::sqrt(risk.variance), "SD agrees with risk_metrics");
}

void test_lambda_changes_the_order() {
    // Order 0-1-2-3 is faster on average, order 0-2-1-3 never varies.
    const auto matrix = [](double risky) {
        return hpc::TravelTimeMatrix{
            {0, risky, 20, inf}, {inf, 0, 10, 20}, {inf, 20, 0, 10}, {inf, inf, inf, 0}};
    };
    const std::vector<hpc::TravelTimeMatrix> scenarios{matrix(0), matrix(40)};
    const hpc::ItineraryProblem problem{0, 3, {1, 2}};
    // 0-1-2-3: totals 20 and 60. 0-2-1-3: 60 in both scenarios.
    check(hpc::exact_search(problem, cost_of(scenarios, 0)).route == hpc::Route{0, 1, 2, 3},
          "lambda 0 prefers the faster route");
    check(hpc::exact_search(problem, cost_of(scenarios, 2)).route == hpc::Route{0, 2, 1, 3},
          "lambda 2 prefers the reliable route");
}

void test_two_opt_recomputes_directed_costs() {
    // Reversing 1-2 looks good on the two border edges only (1+1 instead of
    // 10+10), but walking 2 -> 1 costs 100.
    const std::vector<hpc::TravelTimeMatrix> trap{
        {{0, 10, 1, inf}, {inf, 0, 5, 1}, {inf, 100, 0, 10}, {inf, inf, inf, 0}}};
    const hpc::ItineraryProblem problem{0, 3, {1, 2}};
    const auto kept = hpc::two_opt(problem, {0, 1, 2, 3}, cost_of(trap, 0));
    check(kept.route == hpc::Route{0, 1, 2, 3}, "a costly reversal must be refused");
    near(kept.cost, 25, "directed cost");

    auto cheap = trap;
    cheap[0][2][1] = 5;
    const auto reversed = hpc::two_opt(problem, {0, 1, 2, 3}, cost_of(cheap, 0));
    check(reversed.route == hpc::Route{0, 2, 1, 3}, "a useful reversal must be taken");
    near(reversed.cost, 7, "cost after the reversal");
}

void test_methods_on_random_graphs() {
    std::mt19937_64 rng(42);
    for (int repetition = 0; repetition < 40; ++repetition) {
        const auto scenarios = random_scenarios(rng, 8, 10);
        const hpc::ItineraryProblem problem{6, 1, {0, 7, 2, 5, 3, 4}};
        for (const double lambda : {0.0, 1.0}) {
            const auto results = hpc::optimize_route(problem, scenarios, lambda, {6, 1});
            check(results.size() == 4, "four methods");
            for (const auto& result : results) {
                check(hpc::is_valid_route(problem, result.route), result.method + " route is valid");
                check(result.score.objective >= results[1].score.objective - 1e-9,
                      result.method + " cannot beat the exact optimum");
            }
            check(results[0].route == hpc::Route{6, 0, 7, 2, 5, 3, 4, 1}, "baseline keeps the order");
            check(results[1].evaluations == 720, "exact search tries 6! orders");
            check(results[3].score.objective <= results[2].score.objective + 1e-9,
                  "2-opt cannot make its initial route worse");
        }
    }
    const auto scenarios = random_scenarios(rng, 8, 2);
    const hpc::ItineraryProblem problem{6, 1, {0, 7, 2, 5, 3, 4}};
    check(hpc::optimize_route(problem, scenarios, 0, {5, 1}).size() == 3,
          "the exact method is skipped above its limit");
    throws([&] { hpc::exact_search(problem, cost_of(scenarios, 0), 5); }, "too many stops");
}

void test_small_and_invalid_problems() {
    const std::vector<hpc::TravelTimeMatrix> scenarios{{{0, 4, 9}, {6, 0, 3}, {2, 8, 0}}};
    for (const auto& result : hpc::optimize_route({0, 2, {}}, scenarios, 1, {}))
        near(result.score.objective, 9, result.method + " without stops");
    for (const auto& result : hpc::optimize_route({0, 0, {1}}, scenarios, 1, {}))
        near(result.score.objective, 10, result.method + " round trip");
    throws([&] { hpc::optimize_route({0, 2, {1, 1}}, scenarios, 0, {}); }, "a repeated stop");
    throws([&] { hpc::optimize_route({0, 2, {2}}, scenarios, 0, {}); }, "a stop equal to the end");
    throws([&] { hpc::score_route({0, 1}, scenarios, -1); }, "a negative lambda");
    throws([&] { hpc::two_opt({0, 2, {1}}, {0, 2}, cost_of(scenarios, 0)); }, "an incomplete route");
}

void test_unreachable_legs() {
    // 1 -> 3 is closed in the second scenario only, which still rules it out.
    hpc::TravelTimeMatrix open{{0, 1, 5, inf}, {inf, 0, 1, 1}, {inf, 1, 0, 50}, {inf, inf, inf, 0}};
    auto closed = open;
    closed[1][3] = inf;
    const std::vector<hpc::TravelTimeMatrix> scenarios{open, closed};
    const hpc::ItineraryProblem problem{0, 3, {2, 1}};
    const auto results = hpc::optimize_route(problem, scenarios, 0, {});
    check(!results[0].score.feasible(), "the baseline uses the closed leg");
    check(results[0].score.objective == inf, "an infeasible route costs infinity, not zero");
    for (std::size_t i = 1; i < results.size(); ++i)
        check(results[i].route == hpc::Route{0, 1, 2, 3}, results[i].method + " avoids the closed leg");

    // Nearest neighbor walks into a dead end; 2-opt repairs the route.
    const std::vector<hpc::TravelTimeMatrix> dead_end{
        {{0, 1, 9, inf}, {inf, 0, inf, 1}, {inf, 1, 0, 1}, {inf, inf, inf, 0}}};
    const auto greedy = hpc::nearest_neighbor({0, 3, {1, 2}}, cost_of(dead_end, 0));
    check(!greedy.feasible() && greedy.route == hpc::Route{0, 1, 2, 3}, "dead end is reported");
    near(hpc::two_opt({0, 3, {1, 2}}, greedy.route, cost_of(dead_end, 0)).cost, 11, "2-opt repair");

    const std::vector<hpc::TravelTimeMatrix> none{hpc::TravelTimeMatrix(4, std::vector<double>(4, inf))};
    for (const auto& result : hpc::optimize_route(problem, none, 1, {}))
        check(!result.score.feasible(), result.method + " reports that no route exists");
}

struct TemporaryFolder {
    std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("optimizer_test_" + std::to_string(std::random_device{}()));
    TemporaryFolder() { std::filesystem::create_directories(path); }
    ~TemporaryFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    std::string write(const std::string& name, const std::string& text) const {
        std::ofstream(path / name) << text;
        return (path / name).string();
    }
};

void test_shared_criterion() {
    // Route A costs 10 in 19 scenarios and 30 in one. B always costs 16.
    // J_SD(A) = 11 + sqrt(19) < 16, J_CVaR(A) = 41 > 32.
    std::vector<hpc::TravelTimeMatrix> sample(20, hpc::TravelTimeMatrix(4, std::vector<double>(4, 0)));
    for (auto& matrix : sample) {
        matrix[0][1] = 10;
        matrix[0][2] = 16;
    }
    sample.back()[0][1] = 30;
    const hpc::Route a{0,1,2,3}, b{0,2,1,3};
    for (auto criterion : {hpc::RiskCriterion::SD, hpc::RiskCriterion::CVaR95}) {
        hpc::OptimizerOptions options;
        options.criterion = criterion;
        const auto results = hpc::optimize_route({0,3,{1,2}}, sample, 1, options);
        check(results.at(1).method == "exact" &&
              results.at(1).route == (criterion == hpc::RiskCriterion::SD ? a : b), "criterion changes order");
        for (const auto& r : results)
            near(r.score.objective, hpc::evaluate_route(r.route, sample, 15, 1, {}, criterion).objective,
                 "search agrees with risk module");
        near(hpc::score_route(a, sample, 0, criterion).objective, 11, "zero lambda");
    }
    throws([] { hpc::parse_criterion("cvar90"); }, "unknown criterion");
}

void test_matrix_files() {
    const TemporaryFolder folder;
    const std::string header = "from_name,to_name,found,length_m,estimated_s\n";
    const auto first = folder.write("1.csv", header + "A,B,1,100,70\nA,C,0,0,0\nB,A,1,100,80\n"
                                             "B,C,1,50,40\nC,A,1,9,8\nC,B,1,50,41\r\n");
    const auto second = folder.write("2.csv", header + "A,B,1,100,90\nA,C,1,120,95\nB,A,1,100,80\n"
                                              "B,C,1,50,60\nC,A,1,9,8\nC,B,1,50,41\n");
    const auto set = hpc::load_scenarios({first, second});
    check(set.places == std::vector<std::string>{"A", "B", "C"}, "attraction order");
    near(set.times[0][0][1], 70, "first scenario");
    near(set.times[1][1][2], 60, "second scenario");
    check(set.times[0][0][2] == inf, "found=0 becomes infinity, not zero");
    const auto problem = hpc::make_problem(set, "A", {"B"}, "C");
    near(hpc::optimize_route(problem, set.times, 0, {})[0].score.mean, 130, "route from files");
    near(hpc::load_scenarios({first}, "length_m").times[0][0][1], 100, "another column");

    throws([&] { hpc::make_problem(set, "A", {"X"}, "C"); }, "an unknown attraction");
    throws([&] { hpc::load_scenarios({first}, "missing"); }, "a missing column");
    const auto other = folder.write("3.csv", header + "B,A,1,1,1\nA,B,1,1,1\nB,C,1,1,1\n");
    throws([&] { hpc::load_scenarios({first, other}); }, "a different attraction order");
    const auto invalid = folder.write("4.csv", header + "A,B,1,1,oops\n");
    throws([&] { hpc::load_scenarios({invalid}); }, "a time that is not a number");
}

} // namespace

int main() {
    try {
        test_objective_uses_scenario_totals();
        test_lambda_changes_the_order();
        test_two_opt_recomputes_directed_costs();
        test_methods_on_random_graphs();
        test_small_and_invalid_problems();
        test_unreachable_legs();
        test_matrix_files();
        test_shared_criterion();
        std::cout << "Route optimizer tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
