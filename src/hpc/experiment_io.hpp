#pragma once

#include "stratified.hpp"
#include "parallel_runner.hpp"
#include "yaml.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace hpc::experiment_io {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
inline double elapsed(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}
inline int integer(const std::string& value) {
    if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
        throw std::invalid_argument("expected a positive integer, got '" + value + "'");
    std::size_t end;
    const int n = std::stoi(value, &end);
    if (end != value.size() || n < 1) throw std::invalid_argument("expected positive integer: " + value);
    return n;
}

inline std::vector<double> numbers(const cm::YamlNode& node, const std::string& key) {
    if (node.kind() != cm::YamlNode::Seq || node.size() == 0)
        throw std::invalid_argument(key + " must be a nonempty list");
    std::vector<double> result;
    for (const auto& text : node.strs()) {
        std::size_t end;
        const double x = std::stod(text, &end);
        if (!std::isfinite(x) || end != text.size()) throw std::invalid_argument("invalid " + key);
        result.push_back(x);
    }
    return result;
}

inline std::vector<double> read_bounds(const cm::YamlNode& c) {
    // Under the latent uniform law probabilities are exactly interval lengths.
    auto bounds = numbers(c["boundaries"], "boundaries");
    if (c.has("probabilities")) {
        const auto probabilities = numbers(c["probabilities"], "probabilities");
        if (probabilities.size() + 1 != bounds.size()) throw std::invalid_argument("wrong probability count");
        for (std::size_t h = 0; h < probabilities.size(); ++h)
            if (!(probabilities[h] > 0 && std::abs(probabilities[h] - (bounds[h+1] - bounds[h])) < 1e-12))
                throw std::invalid_argument("probability must equal the latent interval length");
    }
    return bounds;
}

inline std::ofstream csv(const fs::path& path, const std::string& header) {
    std::ofstream out(path);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.precision(17);
    out << header << '\n';
    return out;
}

inline void field(std::ostream& out, double value) {
    out << ',';
    if (std::isfinite(value)) out << value;
}

inline const std::array<std::string, 3> names{"plain", "antithetic", "stratified"};
inline const std::array<Sampling, 3> methods{Sampling::Plain, Sampling::Antithetic, Sampling::Stratified};
struct RawReports {
    std::ofstream raw, tourists;
    explicit RawReports(const fs::path& folder) {
        std::string columns = "method,rep,scenario_id,stratum_id,stratum_probability,scenario_weight,master_seed,"
            "input_seed,scenario_seed,demand_level,demand_multiplier,travel_s,deadline_s,late,excess_s,completed,"
            "completed_tourists,tourists,runtime_s,matrix";
        for (const auto& name : coordinate_names()) columns += "," + name;
        raw = csv(folder / "scenarios.csv", columns);
        tourists = csv(folder / "tourists.csv",
            "method,rep,scenario_id,agent_id,generated,completed,travel_s,late,visit_s,waiting_s");
    }
};

inline void write_raw(RawReports& out, int master, double deadline, const Experiment& experiment, const SamplingPlan& plan,
               const std::vector<ScenarioResult>& results, const std::string& key, std::uint64_t input,
               const fs::path& folder) {
    for (const auto& r : results) {
        const auto h = plan.membership[r.id];
        const auto& level = experiment.model.levels.at(r.inputs.level);
        const bool done = r.completed_tourists == r.tourists;
        auto& raw = out.raw;
        raw << key << ',' << r.id << ',' << h << ',' << plan.strata[h].probability << ',' << plan.weights[r.id]
            << ',' << master << ',' << input << ',' << r.seed << ',' << level.name << ','
            << level.multiplier * experiment.base.demand_multiplier;
        field(raw, done ? r.tourist_travel_seconds : unavailable);
        field(raw, deadline);
        field(raw, done ? double(r.tourist_travel_seconds > deadline) : unavailable);
        field(raw, done ? std::max(0., r.tourist_travel_seconds - deadline) : unavailable);
        raw << ',' << done << ',' << r.completed_tourists << ',' << r.tourists << ',' << r.runtime_seconds
            << ',';
        if (!r.matrix_path.empty()) raw << r.matrix_path.lexically_relative(folder).generic_string();
        for (auto u : r.uniforms) raw << ',' << u;
        raw << '\n';
        for (const auto& t : r.records) {
            out.tourists << key << ',' << r.id << ',' << t.agent_id << ',' << t.generated << ',' << t.completed;
            field(out.tourists, t.completed ? t.travel_seconds : unavailable);
            field(out.tourists, t.completed ? double(t.travel_seconds > deadline) : unavailable);
            out.tourists << ',' << t.visit_seconds << ',' << t.waiting_seconds << '\n';
        }
    }
}

inline void simulate_block(const bg::BelgradeNetwork& network, const Experiment& experiment,
                    const RunOptions& options, const std::vector<Scenario>& block, int threads,
                    std::vector<ScenarioResult>& results) {
    const int offset = static_cast<int>(results.size());
    const int n = offset + static_cast<int>(block.size());
    results.resize(n);
    run_tasks(n-offset, threads, [&](int i) {
        results[offset+i] = run_scenario(network, experiment, block[i], options);
    },experiment.schedule);
    for (int i = offset; i < n; ++i)
        if (results[i].places != results.front().places)
            throw std::logic_error("matrix attraction order mismatch");
}
} // namespace hpc::experiment_io
