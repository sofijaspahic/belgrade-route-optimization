#include "adaptive_sampling.hpp"
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
using namespace hpc;
using namespace hpc::adaptive;
const auto plain = Sampling::Plain, anti = Sampling::Antithetic, strat = Sampling::Stratified;
const std::vector<double> bounds{0,.25,.75,1};
void check(bool ok, const char* label) {
    if (!ok) throw std::runtime_error(label);
}
void near(double x, double y) { check(std::abs(x-y) < 1e-10,"numeric mismatch"); }
template<class F> void rejects(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid design accepted");
}

void planning() {
    const Budget budget{20,20,280};
    const double z = critical_value(.95);
    near(z,1.96);
    near(critical_value(.90),1.6448536269514722);
    const auto a = choose(plain,budget,bounds,{10000},10,z);
    check(a.requested == 385 && a.main == 260 && a.limited,"plain pilot included");
    near(a.predicted,z*100/std::sqrt(260.));
    const auto b = choose(anti,budget,bounds,{2500},10,z);
    check(b.requested == 194 && b.main == 194 && b.main/2 == 97 && !b.limited,"pair count");
    near(b.predicted,z*50/std::sqrt(97.));
    const auto limits = validate_budget(anti,{20,21,279},bounds);
    check(limits.low == 22 && limits.high == 258,"pair rounding");
    check(choose(anti,{20,21,279},bounds,{2500},1,z).main == 258,"largest even main");
    const std::vector<double> v{100,400,900};
    const auto plan = sampling_plan(strat,80,bounds);
    near(design_variance(plan,v),5.625); // 0.3125 + 2.5 + 2.8125
    near(choose(strat,{20,80,280},bounds,v,5,z).predicted,z*std::sqrt(5.625));
    const auto c = choose(strat,budget,bounds,v,5,z);
    check(c.approximate == 70 && c.requested == 71 && c.main == 71 && c.predicted <= 5,"discrete minimum");
    for (int n = 6; n < c.main; ++n)
        check(z*std::sqrt(design_variance(sampling_plan(strat,n,bounds),v)) > 5,"earlier valid N");
    check(choose(strat,{20,20,90},bounds,v,5,z).limited,"true allocation exceeds budget");
    for (auto method : {plain,anti,strat}) {
        const auto d = choose(method,budget,bounds,std::vector<double>(method == strat ? 3 : 1,0),10,z);
        check(d.zero && d.main == 20 && !d.limited,"zero variance fallback");
    }
    rejects([&]{ validate_budget(plain,{1,20,40},bounds); });
    rejects([&]{ validate_budget(anti,{7,20,40},bounds); });
    rejects([&]{ validate_budget(strat,{5,20,40},bounds); });
    rejects([&]{ validate_budget(strat,{6,1,11},bounds); });
    rejects([&]{ validate_budget(anti,{8,9,17},bounds); });
    rejects([&]{ validate_budget(plain,{20,20,39},bounds); });
    for (double e : {0.,-1.,unavailable})
        rejects([&]{ choose(plain,budget,bounds,{100},e,z); });
    for (double x : {-1.,unavailable})
        rejects([&]{ choose(plain,budget,bounds,{x},1,z); });
    rejects([&]{ choose(strat,budget,bounds,{1,2},1,z); });
    rejects([&]{ critical_value(1); });
    auto missed = estimate_sample(sampling_plan(plain,2,{}),{0,100},5);
    check(!achieved(missed,z,1),"missed target");
    missed.complete = false;
    check(!achieved(missed,z,1000),"incomplete sample");
    for (int n : {8,20,40,280}) {
        auto tail = summarize_risk(std::vector<double>(n,42),1);
        check(tail.tail_count == std::size_t((n+19)/20),"tail count");
        near(tail.tail_mass,.05);
    }
}

void streams() {
    std::set<std::uint64_t> ids;
    for (int r = 0; r < 3; ++r)
        for (int m = 0; m < 3; ++m)
            for (auto phase : {Phase::Pilot,Phase::Main,Phase::Fixed,Phase::Matched}) {
                const auto s = seeds(5001,r,m,phase,280);
                const auto again = seeds(5001,r,m,phase,280);
                check(s.input == again.input && s.simulator == again.simulator,"seed reproducibility");
                check(ids.insert(s.input).second,"duplicate input stream");
                for (int i = 0; i < 280; ++i)
                    check(ids.insert(s.simulator+i).second,"simulator overlap");
            }
}

Estimate quadratic(Sampling method, int n, Seeds s) {
    const auto plan = sampling_plan(method,n,bounds);
    std::vector<double> x;
    for (const auto& point : draw_block(plan,s.input,s.simulator)) {
        const double u = point.uniforms[kDemandLevel];
        x.push_back(u*u);
    }
    return estimate_sample(plan,x,1);
}

void analytic(Sampling method, int m, const char* name) {
    constexpr int repeats = 1000;
    constexpr double eps = .06, z = 1.96, mu = 1./3;
    const Budget b{20,20,180};
    Moments error,squared,requested,main,coverage,hits;
    for (int r = 0; r < repeats; ++r) {
        const auto pilot = quadratic(method,b.pilot,seeds(4201,r,m,Phase::Pilot,b.maximum));
        std::vector<double> v;
        for (auto& unit : pilot.within) v.push_back(unit.variance());
        const auto d = choose(method,b,bounds,v,eps,z);
        check(d.main+b.pilot <= b.maximum,"budget");
        const auto x = quadratic(method,d.main,seeds(4201,r,m,Phase::Main,b.maximum));
        const double e = x.risk.mean-mu;
        error.add(e);
        squared.add(e*e);
        requested.add(d.requested);
        main.add(d.main);
        coverage.add(x.low <= mu && mu <= x.high);
        hits.add(achieved(x,z,eps));
    }
    const double se = std::sqrt(error.variance()/repeats);
    check(std::abs(error.mean) < 5*se,"U^2 bias exceeds five Monte Carlo SEs");
    std::cout << name << " bias=" << error.mean << " bias_se=" << se << " rmse=" << std::sqrt(squared.mean)
              << " requested=" << requested.mean << " main=" << main.mean << " total=" << main.mean+b.pilot
              << " coverage=" << coverage.mean << " coverage_se=" << std::sqrt(coverage.variance()/repeats)
              << " hits=" << hits.mean << " hits_se=" << std::sqrt(hits.variance()/repeats) << '\n';
}
} // namespace

int main() {
    try {
        planning();
        streams();
        analytic(plain,0,"plain");
        analytic(anti,1,"antithetic");
        analytic(strat,2,"stratified");
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
