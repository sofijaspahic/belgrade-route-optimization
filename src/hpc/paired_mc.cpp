#include "monte_carlo.hpp"
#include "parallel_runner.hpp"
#include "pair_correlation.hpp"
#include "yaml.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <numeric>

namespace {
using namespace hpc;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
#include "study_common.hpp"
#include "paired_experiment.hpp"

struct NinaSampler {
    ScenarioModel model;
    struct Draw { std::vector<double> inputs; std::uint64_t seed; };
    std::string columns() const {
        std::string result;
        for (const auto& name : coordinate_names()) result += "," + name;
        return result;
    }
    std::vector<Draw> inputs(int n, int input_seed, int seed, bool paired) const {
        const auto plain = plain_scenarios(n, input_seed, seed);
        std::vector<Draw> points;
        for (int i = 0; i < n; ++i) {
            auto u = plain[i].uniforms;
            if (paired && i % 2) {
                u = points.back().inputs;
                for (auto& v : u) v = 1 - v;
            }
            points.push_back({std::move(u), plain[i].simulator_seed});
        }
        return points;
    }
    bg::BelgradeConfig config(const bg::BelgradeConfig& base, const Draw& d) const {
        auto cfg = make_config(base, make_inputs(d.inputs, base, model), d.seed);
        cfg.collect_delays = false;
        return cfg;
    }
    void run(int n, int threads, const Task& f) const { run_tasks(n, threads, f); }
};
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 3) throw std::invalid_argument("usage: paired_mc config.yaml output_directory");
        const auto yaml = cm::YamlNode::load_file(argv[1]);
        const auto experiment = load_experiment(yaml, ".");
        const auto& c = yaml["study"];
        const fs::path dir = argv[2];
        if (!fs::create_directories(dir)) throw std::runtime_error("use a new output directory");
        fs::copy_file(argv[1], dir / "config.yaml");
        bg::BelgradeNetwork network;
        network.load(experiment.base.data_dir, experiment.base.network_options);
        const int workers = std::min(hardware_threads(), c["threads"].integer(8));
        monte_carlo(network, experiment.base, c, dir, workers, NinaSampler{experiment.model});
        std::cout << "Ready: " << dir.string() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
