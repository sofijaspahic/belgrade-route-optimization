#include "study.hpp"
#include "statistics.hpp"
#include <cmath>
#include <stdexcept>

int main() {
    std::mt19937_64 rng(123);
    const auto a = hpc::draw(rng, 10);
    const auto b = hpc::opposite(a, 11);
    if (a.seed == b.seed) return 1;
    for (size_t i = 0; i < a.inputs.size(); ++i)
        if (a.inputs[i] + b.inputs[i] != 1) return 2;
    if (std::abs(hpc::pair_correlation({1, 4, 2, 3, 3, 2, 4, 1}) + 1) > 1e-10) return 3;
    const auto d = hpc::describe({1, 2, 3});
    if (std::abs(d.ci_low - (2 - 1.96 / std::sqrt(3.0))) > 1e-10) return 4;
    std::vector<double> values(280, 0);
    for (int i = 0; i < 14; ++i) values[i] = 100;
    const auto r = hpc::summarize_risk(values, 50);
    if (std::abs(r.cvar95 - 100) > 1e-9 || std::abs(r.deadline_probability - 0.05) > 1e-9) return 5;
    return 0;
}
