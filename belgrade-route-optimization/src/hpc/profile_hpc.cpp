// One independent observation. The campaign driver balances order and checks results.
#include "experiment_io.hpp"
#include "optimizer.hpp"
#include <omp.h>
#include <algorithm>
#include <iostream>

namespace {
using namespace hpc;
using namespace hpc::experiment_io;

void measure(const fs::path& file, const fs::path& dir) {
    const auto yaml = cm::YamlNode::load_file(file.string());
    const auto& c = yaml["benchmark"];
    const int n = integer(c["scenarios"].str(""));
    const int threads = integer(c["threads"].str(""));
    const int master = integer(c["master_seed"].str(""));
    const int first = integer(yaml["simulation"]["seed"].str(""));
    const auto method = c["method"].str("plain");
    const auto found = std::find(names.begin(),names.end(),method);
    if (found == names.end()) throw std::invalid_argument("unknown sampling method");
    const auto experiment = load_experiment(yaml,".");
    const auto& mc = yaml["monte_carlo"];
    const double deadline = mc["deadline_s"].num(-1);
    const auto& tour = experiment.base.tourist_itinerary;
    if (deadline < 0 || !experiment.base.tourists || tour.attraction_names.size() > 12)
        throw std::invalid_argument("check deadline, tourist count and route length");
    if (!fs::create_directories(dir)) throw std::runtime_error("use a fresh output path");
    fs::copy_file(file,dir/"config.yaml");
    const auto start = Clock::now();
    bg::BelgradeNetwork network;
    network.load(experiment.base.data_dir,experiment.base.network_options);
    const double load = elapsed(start);
    auto t = Clock::now();
    const auto plan = sampling_plan(methods[found-names.begin()],n,read_bounds(c));
    const auto block = draw_block(plan,master,first);
    const double generate = elapsed(t);
    t = Clock::now();
    const auto results = run_monte_carlo(network,experiment,block,{dir,false,true},threads);
    const double batch = elapsed(t);
    t = Clock::now();
    const ScenarioSet set{results.front().places,matrices_of(results)};
    const auto problem = make_problem(set,tour.start_name,tour.attraction_names,tour.end_name);
    const double aggregate = elapsed(t);
    t = Clock::now();
    const auto estimate = estimate_tours(plan,results,deadline);
    const double statistics = elapsed(t);
    OptimizerOptions options;
    options.exact_max_stops = 7;
    options.timing_repetitions = 1;
    options.weights = plan.weights;
    options.criterion = parse_criterion(mc["criterion"].str("cvar95"));
    t = Clock::now();
    // Hold-out sets must never participate in route search.
    const auto routes = c["optimize"].boolean(true)
        ? optimize_route(problem,set.times,mc["lambda"].num(1),options)
        : std::vector<OptimizationResult>{};
    const double optimization = elapsed(t);
    t = Clock::now();
    RawReports raw(dir);
    write_raw(raw,master,deadline,experiment,plan,results,method+",1",master,dir);
    raw.raw.close();
    raw.tourists.close();
    auto scores = csv(dir/"routes.csv","method,order,objective,mean,sd,evaluations");
    for (const auto& r : routes) {
        scores << r.method << ',';
        for (auto i : r.route) scores << set.places.at(i) << '|';
        scores << ',' << r.score.objective << ',' << r.score.mean << ',' << r.score.standard_deviation
               << ',' << r.evaluations << '\n';
    }
    scores.close();
    auto stats = csv(dir/"statistics.csv","complete,p_incomplete,mean_s,variance_s2,estimator_variance_s2,se_s,"
        "ci_low,ci_high,p_late,individual_p_late,expected_excess_s,var95_s,cvar95_s");
    stats << estimate.complete << ',' << estimate.incomplete;
    const auto& risk = estimate.risk;
    for (double x : {risk.mean,risk.variance,estimate.estimator_variance,estimate.se,estimate.low,estimate.high,
                     risk.deadline_probability,estimate.individual_late,risk.expected_excess,risk.var95,risk.cvar95})
        field(stats,estimate.complete ? x : unavailable);
    stats << '\n';
    stats.close();
    const double output = elapsed(t);
    const double total = elapsed(start);

    // Everything below is diagnostic and outside the measured workload.
    const int actual = results.front().team_size;
    std::vector<double> work(actual), longest(actual);
    std::vector<int> counts(actual);
    const bool detailed = experiment.base.profile_phases;
    const std::array<const char*,11> labels{"preparation","initialization","simulation","delay_collection",
        "occupancy_density","crowd","template_routes","matrix_generation","matrix_routes","matrix_write","matrix_read"};
    std::array<double,labels.size()> sums{};
    double sum = 0, maximum = 0;
    auto tasks = csv(dir/"tasks.csv","scenario_id,thread_id,scenario_seed,demand_value,total_scenario_time_s,completed,"
        "preparation_time_s,initialization_time_s,simulation_time_s,delay_collection_time_s,occupancy_density_time_s,"
        "crowd_time_s,template_routes_time_s,matrix_generation_time_s,matrix_routes_time_s,matrix_write_time_s,matrix_read_time_s");
    for (const auto& r : results) {
        const int id = r.thread_id;
        if (r.team_size != actual || id < 0 || id >= actual) throw std::logic_error("inconsistent team");
        work[id] += r.runtime_seconds;
        longest[id] = std::max(longest[id],r.runtime_seconds);
        ++counts[id];
        sum += r.runtime_seconds;
        maximum = std::max(maximum,r.runtime_seconds);
        tasks << r.id << ',' << id << ',' << r.seed << ','
              << experiment.model.levels.at(r.inputs.level).multiplier * experiment.base.demand_multiplier
              << ',' << r.runtime_seconds << ',' << (r.completed_tourists == r.tourists);
        const auto& q = r.timing;
        std::size_t i = 0;
        for (double x : {q.preparation,q.initialization,q.simulation,q.delays,q.occupancy,q.crowd,q.template_routes,
                         q.matrix,q.matrix_routes,q.write,q.read}) {
            sums[i++] += x;
            field(tasks,detailed ? x : unavailable);
        }
        tasks << '\n';
    }
    auto workers = csv(dir/"workers.csv","thread_id,scenario_count,total_task_time_s,mean_task_time_s,max_task_time_s");
    for(int i=0;i<actual;++i)
        workers << i << ',' << counts[i] << ',' << work[i] << ',' << (counts[i] ? work[i]/counts[i] : 0)
                << ',' << longest[i] << '\n';
    auto phases = csv(dir/"timing.csv","phase,measurement_type,elapsed_time_s");
    auto wall = [&](const char* name,double value){ phases << name << ",wall," << value << '\n'; };
    wall("network",load);
    wall("generation",generate);
    wall("batch",batch);
    wall("aggregation",aggregate);
    wall("statistics",statistics);
    wall("optimization",optimization);
    wall("output",output);
    wall("total",total);
    if (detailed) for(std::size_t i=0;i<labels.size();++i)
        phases << labels[i] << ",scenario_sum," << sums[i] << '\n';
    const double peak = *std::max_element(work.begin(),work.end());
    auto meta = csv(dir/"observation.csv","build_type,compiler,openmp,omp_processors,actual_threads,tourist_count,"
        "location_count,catalog_count,total_wall_time_s,batch_s,optimization_s,scenario_sum_s,scenario_mean_s,"
        "scenario_max_s,thread_max_s,thread_mean_s,imbalance,status");
    meta << HPC_BUILD_TYPE << ',' << HPC_COMPILER << ',' << _OPENMP << ',' << hardware_threads() << ','
         << actual << ',' << experiment.base.tourists << ',' << tour.attraction_names.size()+2 << ',' << set.places.size()
         << ',' << total << ',' << batch << ',' << optimization << ',' << sum << ',' << sum/n << ',' << maximum
         << ',' << peak << ',' << sum/actual << ',' << peak*actual/sum << ','
         << (estimate.complete ? "ok" : "incomplete") << '\n';
    // Verify the actual optimizer inputs without exporting a second copy of the matrices.
    std::uint64_t hash = 14695981039346656037ULL;
    auto mix = [&](const void* ptr, std::size_t length) {
        const auto* bytes = static_cast<const unsigned char*>(ptr);
        for (std::size_t i=0;i<length;++i) hash = (hash ^ bytes[i]) * 1099511628211ULL;
    };
    for (const auto& place : set.places) mix(place.c_str(),place.size()+1);
    for (const auto& matrix : set.times)
        for (const auto& row : matrix) mix(row.data(),row.size()*sizeof(double));
    std::ofstream(dir/"matrix.checksum") << hash << '\n';
}
} // namespace

int main(int argc,char** argv) {
    try {
        if (argc != 3) throw std::invalid_argument("usage: profile_hpc config.yaml NEW_FOLDER");
        measure(argv[1],argv[2]);
    } catch(const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}
