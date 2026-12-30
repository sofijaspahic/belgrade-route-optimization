double median_time(std::vector<double> times) {
    std::sort(times.begin(), times.end());
    const auto n = times.size();
    return (times[(n - 1) / 2] + times[n / 2]) / 2;
}
struct Outcome {
    int completed = 0, late = 0, generated = 0;
    double travel = 0, waiting = 0;
};
Outcome outcome(const bg::BelgradeResult& r, double deadline) {
    Outcome o;
    for (const auto& t : r.tourist_records) {
        o.generated += t.generated;
        if (!t.completed) continue;
        ++o.completed;
        o.late += t.travel_seconds > deadline;
        o.travel += t.travel_seconds;
        o.waiting += t.waiting_seconds;
    }
    if (o.completed) {
        o.travel /= o.completed;
        o.waiting /= o.completed;
    }
    return o;
}
bg::BelgradeResult simulate(const bg::BelgradeNetwork& network, const bg::BelgradeConfig& cfg) {
    auto r = bg::run_belgrade(network, cfg);
    if (!r.safe()) throw std::runtime_error("safety check failed for seed " + std::to_string(cfg.seed));
    return r;
}

template <class Sampler>
void monte_carlo(const bg::BelgradeNetwork& network, bg::BelgradeConfig base,
                 const cm::YamlNode& c, const fs::path& dir, int workers, const Sampler& sampler) {
    const auto tour = read_tour(c, base, "short");
    base.tourist_itinerary = tour.itinerary;
    base.steps = static_cast<int>(7200 / base.dt);
    const int reps = c["mc_repetitions"].integer(0), n = c["mc_size"].integer(0);
    if (n < 20 || n % 2 || reps < 2) throw std::invalid_argument("need even MC size >=20 and >=2 repeats");
    auto raw = csv(dir / "mc_raw.csv", "method,rep,seed,input_seed" + sampler.columns() + ",travel_s,late_fraction,completed");
    auto estimates = csv(dir / "mc_estimates.csv", "method,rep,n,tail_count,mean_s,p_late,cvar95_s,pair_corr,wall_s");
    auto stats = csv(dir / "mc_summary.csv", "method,n,repeats,mean_s,variance_mean_s2,mean_p_late,variance_p_late,mean_cvar95_s,variance_cvar95_s2,mean_pair_corr,median_wall_s");
    for (const std::string method : {"plain", "antithetic"}) {
        const bool paired = method == "antithetic";
        std::vector<std::vector<double>> samples(reps), late(reps);
        std::vector<double> elapsed, correlations;
        for (int rep = 0; rep < reps; ++rep) {
            const int input_seed = c["mc_input_seed"].integer(0) + rep + (paired ? 10000 : 0);
            const int seed = c["mc_sim_seed"].integer(0) + rep * n;
            auto inputs = sampler.inputs(n, input_seed, seed, paired);
            std::vector<Outcome> results(n);
            const auto begin = Clock::now();
            sampler.run(n, std::min(n, workers), [&](int i) {
                const auto cfg = sampler.config(base, inputs[i]);
                results[i] = outcome(simulate(network, cfg), tour.deadline);
            });
            elapsed.push_back(std::chrono::duration<double>(Clock::now() - begin).count());
            for (int i = 0; i < n; ++i) {
                const auto& o = results[i];
                if (o.completed != base.tourists) throw std::runtime_error("incomplete MC tour, seed " + std::to_string(inputs[i].seed));
                samples[rep].push_back(o.travel);
                late[rep].push_back(double(o.late) / o.completed);
                raw << method << ',' << rep + 1 << ',' << inputs[i].seed << ',' << input_seed;
                for (double u : inputs[i].inputs) raw << ',' << u;
                raw << ',' << o.travel << ',' << late[rep].back() << ',' << o.completed << '\n';
            }
            raw.flush();
            if (paired) correlations.push_back(pair_correlation(samples[rep]));
            std::cout << method << " " << rep + 1 << "/" << reps << " " << elapsed.back() << " s" << std::endl;
        }
        for (int size : {20, 50, 100, 200, 280}) {
            if (size > n) continue;
            std::vector<double> means, probabilities, tails;
            for (int rep = 0; rep < reps; ++rep) {
                const auto& sample = samples[rep];
                const auto risk = summarize_risk({sample.begin(), sample.begin() + size}, tour.deadline);
                means.push_back(risk.mean);
                probabilities.push_back(summarize_risk({late[rep].begin(), late[rep].begin() + size}, 1.0).mean);
                tails.push_back(risk.cvar95);
                estimates << method << ',' << rep + 1 << ',' << size << ',' << size / 20.0 << ',' << risk.mean
                          << ',' << probabilities.back() << ',' << risk.cvar95 << ',';
                if (size == n && paired) estimates << correlations[rep];
                estimates << ',';
                if (size == n) estimates << elapsed[rep];
                estimates << '\n';
            }
            stats << method << ',' << size << ',' << reps;
            for (const auto* values : {&means, &probabilities, &tails}) {
                const auto s = summarize_risk(*values, 1e9);
                stats << ',' << s.mean << ',' << s.variance * reps / (reps - 1);
            }
            stats << ',';
            if (paired && size == n) stats << std::accumulate(correlations.begin(), correlations.end(), 0.0) / reps;
            stats << ',';
            if (size == n) stats << median_time(elapsed);
            stats << std::endl;
        }
    }
}
