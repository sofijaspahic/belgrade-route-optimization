#include "variance_reduction.hpp"
#include "yaml.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>

namespace {

struct Campaign {
    double squared_error = 0;
    double mean = 0;
    double sum_squared = 0;

    void add(double estimate, double truth, int repetition) {
        const double error = estimate - truth;
        squared_error += error * error;
        const double delta = estimate - mean;
        mean += delta / repetition;
        sum_squared += delta * (estimate - mean);
    }
};

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::invalid_argument("usage: monte_carlo_demo <config.yaml>");
        const auto config = cm::YamlNode::load_file(argv[1]);
        const int budget = config["evaluations_per_method"].integer(200);
        const int repetitions = config["repetitions"].integer(1000);
        const int seed = config["seed"].integer(20261209);
        if (budget < 4 || budget % 2 || repetitions < 2 || seed < 0)
            throw std::invalid_argument("use an even budget >= 4, at least two repetitions and a nonnegative seed");

        std::mt19937_64 plain_rng(seed), paired_rng(static_cast<unsigned>(seed) + 1u);
        constexpr double truth = 1.0 / 3.0;
        const auto response = [](double u) { return u * u; };
        Campaign plain, paired;
        double correlation = 0;
        for (int i = 1; i <= repetitions; ++i) {
            const auto a = hpc::estimate_plain(plain_rng, budget, response);
            const auto b = hpc::estimate_antithetic(paired_rng, budget, response);
            plain.add(a.mean, truth, i);
            paired.add(b.mean, truth, i);
            correlation += b.pair_correlation;
        }
        std::cout << "Evaluations per method per repetition: " << budget
                  << "\nRepetitions: " << repetitions
                  << "\nExact mean: " << truth
                  << "\nPlain RMSE: " << std::sqrt(plain.squared_error / repetitions)
                  << "\nAntithetic RMSE: " << std::sqrt(paired.squared_error / repetitions)
                  << "\nVariance reduction factor: " << plain.sum_squared / paired.sum_squared
                  << "\nMean within-pair correlation: " << correlation / repetitions << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
