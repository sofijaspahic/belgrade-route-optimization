#include "adaptive_sampling.hpp"
#include "experiment_io.hpp"
#include <algorithm>
#include <iostream>
#include <map>

namespace {
using namespace hpc;
using namespace hpc::adaptive;
using namespace hpc::experiment_io;

struct Settings {
    Budget budget;
    int master, reps, threads, fixed, stride;
    double deadline, epsilon, confidence, z;
    bool matched;
    std::vector<double> bounds;
};

Settings settings(const cm::YamlNode& config, const char* threads) {
    const auto& c = config["adaptive"];
    const std::vector<std::string> keys{"pilot_n","min_main_n","max_total_n","fixed_n","threads","master_seed",
        "replications","boundaries","probabilities","epsilon_s","confidence","matched"};
    for (const auto& key : c.keys())
        if (std::find(keys.begin(),keys.end(),key) == keys.end())
            throw std::invalid_argument("unknown adaptive setting: " + key);
    auto count = [&](const char* key){ return integer(c[key].str("")); };
    Settings s;
    s.budget = {count("pilot_n"),count("min_main_n"),count("max_total_n")};
    s.fixed = count("fixed_n");
    s.stride = std::max(s.fixed,s.budget.maximum);
    s.master = count("master_seed");
    s.reps = count("replications");
    s.bounds = read_bounds(c);
    s.threads = threads ? integer(threads) : (c["threads"].str("auto") == "auto" ?
                hardware_threads() : count("threads"));
    s.deadline = config["monte_carlo"]["deadline_s"].num(-1);
    s.epsilon = c["epsilon_s"].num(-1);
    s.confidence = c["confidence"].num(.95);
    s.z = critical_value(s.confidence);
    s.matched = c["matched"].boolean(false);
    if (!(s.deadline >= 0 && std::isfinite(s.deadline) && s.epsilon > 0 && std::isfinite(s.epsilon)))
        throw std::invalid_argument("invalid deadline_s or epsilon_s");
    seeds(s.master,s.reps-1,2,Phase::Matched,s.stride);
    for (auto method : methods) {
        validate_budget(method,s.budget,s.bounds);
        sampling_plan(method,s.fixed,s.bounds);
    }
    return s;
}

struct Stage {
    int n = 0;
    Seeds seed{};
    Estimate x;
    double generation = 0, execution = 0, stats = 0;
    double time() const { return generation+execution+stats; }
};

struct Run {
    Stage pilot, main;
    Decision decision;
    int calls() const { return pilot.n + main.n; }
    double time() const { return pilot.time() + main.time(); }
};

struct Series {
    const Settings& s;
    const Experiment& experiment;
    const bg::BelgradeNetwork& network;
    fs::path folder;
    int m, rep;
    std::ofstream& units;

    Stage sample(Phase phase, const std::string& label, int n) const {
        const auto dir = folder / names[m] / std::to_string(rep+1) / label;
        const RunOptions options{dir,false,true};
        fs::create_directories(experiment.io == MatrixIO::Memory ? dir : dir / "matrices");
        Stage a;
        a.n = n;
        a.seed = seeds(s.master,rep,m,phase,s.stride);
        auto start = Clock::now();
        const auto plan = sampling_plan(methods[m],n,s.bounds);
        const auto block = draw_block(plan,a.seed.input,a.seed.simulator);
        a.generation = elapsed(start);
        start = Clock::now();
        std::vector<ScenarioResult> results;
        simulate_block(network,experiment,options,block,s.threads,results);
        a.execution = elapsed(start);
        start = Clock::now();
        a.x = estimate_tours(plan,results,s.deadline,s.z);
        a.stats = elapsed(start);

        RawReports raw(dir);
        const auto key = names[m] + "," + std::to_string(rep+1);
        write_raw(raw,s.master,s.deadline,experiment,plan,results,key,a.seed.input,dir);
        raw.raw.close();
        raw.tourists.close();
        for (std::size_t h = 0; h < plan.strata.size(); ++h) {
            const auto& stratum = plan.strata[h];
            units << key << ',' << label << ',' << a.seed.input << ',' << a.seed.simulator << ',' << h
                  << ',' << stratum.lower << ',' << stratum.upper << ',' << stratum.probability
                  << ',' << stratum.count << ',' << (methods[m] == Sampling::Antithetic ? stratum.count/2 : stratum.count);
            field(units,a.x.complete ? a.x.within[h].mean : unavailable);
            field(units,a.x.complete ? a.x.within[h].variance() : unavailable);
            units << ',' << a.x.incomplete << ',' << a.x.individual_incomplete << '\n';
        }
        return a;
    }

    Run adaptive_run() const {
        Run r;
        r.pilot = sample(Phase::Pilot,"pilot",s.budget.pilot);
        if (!r.pilot.x.complete) return r;
        const auto start = Clock::now();
        std::vector<double> variances;
        for (const auto& unit : r.pilot.x.within) variances.push_back(unit.variance());
        r.decision = choose(methods[m],s.budget,s.bounds,variances,s.epsilon,s.z);
        r.pilot.stats += elapsed(start);
        // The plan is frozen here. No inspection of main outcomes can extend it.
        r.main = sample(Phase::Main,"main",r.decision.main);
        return r;
    }
};

const std::string header =
    "method,sampling_policy,replication,master_seed,pilot_seed,main_seed,threads,epsilon_s,confidence,"
    "pilot_n,approx_main_n,requested_main_n,requested_is_lower_bound,actual_main_n,total_simulations,"
    "budget_limited,zero_pilot_variance,predicted_half_width_s,achieved_half_width_s,target_achieved,"
    "mean_s,variance_s2,estimator_variance_s2,standard_error_s,ci_lower_s,ci_upper_s,p_late,individual_p_late,"
    "expected_excess_s,var95_s,cvar95_s,tail_count,tail_mass,p_incomplete,individual_p_incomplete,"
    "pilot_p_incomplete,status,pilot_generation_s,pilot_execution_s,pilot_statistics_s,pilot_runtime_s,"
    "main_generation_s,main_execution_s,statistics_runtime_s,main_runtime_s,total_runtime_s";

struct Summary {
    int complete = 0, hits = 0, limited = 0;
    Moments calls, time, means, se, width, late, individual, excess, var, cvar, incomplete;
};
using Summaries = std::map<std::string,Summary>;

void record(const Series& series, std::ofstream& out, Summaries& table, const std::string& policy, const Run& r) {
    const auto& s = series.s;
    const auto& a = r.main;
    const auto& p = r.pilot;
    const auto& d = r.decision;
    const auto& x = a.x;
    const auto& risk = x.risk;
    const bool valid = a.n && x.complete;
    const bool hit = valid && achieved(x,s.z,s.epsilon);
    const auto status = !a.n ? "pilot_incomplete" : !valid ? "main_incomplete" :
                        hit ? "target_met" : "target_missed";
    const auto key = names[series.m] + "," + policy;
    out << key << ',' << series.rep+1 << ',' << s.master << ',';
    if (p.n) out << p.seed.input;
    out << ',';
    if (a.n) out << a.seed.input;
    out << ',' << s.threads << ',' << s.epsilon << ',' << s.confidence << ',' << p.n;
    field(out,p.n && a.n ? d.approximate : unavailable);
    field(out,!a.n ? unavailable : p.n ? d.requested : a.n);
    out << ',' << d.lower_bound << ',' << a.n << ',' << r.calls() << ',' << d.limited << ',' << d.zero;
    field(out,d.predicted);
    field(out,valid ? s.z*x.se : unavailable);
    field(out,valid ? double(hit) : unavailable);
    for (double v : {risk.mean,risk.variance,x.estimator_variance,x.se,x.low,x.high,risk.deadline_probability,
                     x.individual_late,risk.expected_excess,risk.var95,risk.cvar95,double(risk.tail_count),risk.tail_mass})
        field(out,valid ? v : unavailable);
    field(out,a.n ? x.incomplete : unavailable);
    field(out,a.n ? x.individual_incomplete : unavailable);
    field(out,p.n ? p.x.incomplete : unavailable);
    out << ',' << status;
    for (double t : {p.generation,p.execution,p.stats,p.time(),a.generation,a.execution,a.stats,a.time(),r.time()})
        field(out,t);
    out << std::endl;
    std::cout << key << " rep=" << series.rep+1 << " calls=" << r.calls() << " " << status << std::endl;
    if (d.zero) std::cerr << "Warning: zero pilot variance, using minimum main sample\n";
    auto& y = table[key];
    y.time.add(r.time());
    y.calls.add(r.calls());
    y.limited += d.limited;
    if (a.n) y.incomplete.add(x.incomplete);
    if (!valid) return;
    ++y.complete;
    y.hits += hit;
    y.means.add(risk.mean);
    y.se.add(x.se);
    y.width.add(s.z*x.se);
    y.late.add(risk.deadline_probability);
    y.individual.add(x.individual_late);
    y.excess.add(risk.expected_excess);
    y.var.add(risk.var95);
    y.cvar.add(risk.cvar95);
}

void summarize(const Summaries& table, const fs::path& folder, int reps) {
    auto out = csv(folder/"comparison.csv",
        "method,sampling_policy,replications,complete,limited,hits,target_percent,mean_calls,mean_time_s,"
        "mean_s,empirical_variance_s2,average_se_s,average_half_width_s,p_late,individual_p_late,"
        "expected_excess_s,var95_s,cvar95_s,p_incomplete,speedup_adaptive,savings_calls_pct,savings_time_pct");
    for (const auto& [key,y] : table) {
        const auto& fixed = table.at(key.substr(0,key.find(',')) + ",fixed");
        const bool full = y.complete == reps;
        out << key << ',' << y.time.n << ',' << y.complete << ',' << y.limited << ',' << y.hits
            << ',' << 100.*y.hits/y.time.n << ',' << y.calls.mean << ',' << y.time.mean;
        for (double v : {y.means.mean,y.means.variance(),y.se.mean,y.width.mean,y.late.mean,
                         y.individual.mean,y.excess.mean,y.var.mean,y.cvar.mean})
            field(out,full ? v : unavailable);
        field(out,y.incomplete.n == reps ? y.incomplete.mean : unavailable);
        if (full && fixed.complete == reps && key.find(",adaptive") != std::string::npos) {
            field(out,fixed.time.mean/y.time.mean);
            field(out,100*(1-y.calls.mean/fixed.calls.mean));
            field(out,100*(1-y.time.mean/fixed.time.mean));
        } else out << ",,,";
        out << '\n';
    }
    out.close();
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3 || argc > 4)
            throw std::invalid_argument("usage: adaptive_mc config.yaml NEW_DIRECTORY [threads]");
        const auto yaml = cm::YamlNode::load_file(argv[1]);
        const auto s = settings(yaml,argc == 4 ? argv[3] : nullptr);
        const auto experiment = load_experiment(yaml,".");
        if (experiment.base.tourists <= 0) throw std::invalid_argument("expected tourists");
        const fs::path folder = argv[2];
        if (!fs::create_directories(folder)) throw std::runtime_error("use a new output directory");
        fs::copy_file(argv[1],folder/"config.yaml");
        bg::BelgradeNetwork network;
        network.load(experiment.base.data_dir,experiment.base.network_options);
        auto out = csv(folder/"replications.csv",header);
        auto units = csv(folder/"units.csv","method,rep,phase,input_seed,first_simulator_seed,stratum_id,"
            "lower,upper,probability,calls,independent_units,unit_mean_s,unit_variance_s2,p_incomplete,individual_p_incomplete");
        Summaries table;
        for (int rep = 0; rep < s.reps; ++rep) {
            for (int j = 0; j < 3; ++j) {
                const int m = (rep+j)%3;
                const Series series{s,experiment,network,folder,m,rep,units};
                auto baseline = [&](Phase phase, const std::string& policy, int n) {
                    Run r;
                    r.main = series.sample(phase,policy,n);
                    record(series,out,table,policy,r);
                };
                const bool fixed_first = (rep+m)%2 == 0;
                if (fixed_first) baseline(Phase::Fixed,"fixed",s.fixed);
                const auto r = series.adaptive_run();
                record(series,out,table,"adaptive",r);
                if (!fixed_first) baseline(Phase::Fixed,"fixed",s.fixed);
                if (s.matched && r.main.n) baseline(Phase::Matched,"matched",r.calls());
            }
        }
        units.close();
        out.close();
        summarize(table,folder,s.reps);
        std::cout << "Results: " << folder.string() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
}
