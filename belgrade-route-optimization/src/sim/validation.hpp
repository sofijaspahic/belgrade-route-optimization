// validation.hpp — run identical scenarios with our ORCA engine and with the RVO2 library
// and compare the results. This is how we show that our own implementation is correct.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "crowd.hpp"
#include "yaml.hpp"

namespace cm {

// Minimal common interface over both engines.
class Engine {
public:
    virtual ~Engine() = default;
    virtual const char* name() const = 0;
    virtual int add_agent(const Vec2& p, double radius, double max_speed) = 0;
    virtual void add_wall(const Vec2& a, const Vec2& b) = 0;
    virtual void finalize() {}
    virtual void set_pref_velocity(int i, const Vec2& v) = 0;
    virtual void set_position(int i, const Vec2& p) = 0;
    virtual void step() = 0;
    virtual Vec2 position(int i) const = 0;
    virtual Vec2 velocity(int i) const = 0;
    virtual int size() const = 0;
};

std::unique_ptr<Engine> make_own_engine(const CrowdParams& p);
// Returns nullptr when the program was built without RVO2 (cmake -DWITH_RVO2=OFF).
std::unique_ptr<Engine> make_rvo2_engine(const CrowdParams& p);
bool rvo2_available();

struct CircleResult {
    std::string engine;
    double completion_s = 0;      // time until every agent reached its goal
    double mean_arrival_s = 0;    // mean individual arrival time
    double min_distance = 0;      // smallest center distance between any two agents
    double overlap_ratio = 0;     // share of (pair, step) samples with distance < sum of radii
    double ms_per_step = 0;
    bool finished = false;
};

struct CorridorRow {
    std::string engine;
    double density_target = 0, density = 0, mean_speed = 0, flow = 0, ms_per_step = 0;
};

// Agents on a circle walk to the antipodal point (the classic RVO2 example).
// `jitter_seed` > 0 moves every start position by a tiny random offset (same for both engines).
CircleResult run_circle(Engine& e, const YamlNode& cfg, const CrowdParams& p, int jitter_seed = 0);

// Runs both engines in lockstep on the same scenario and reports the first step at which
// any agent position differs by more than `tol` meters (-1 = never) and the maximum difference.
struct Agreement { int agents = 0; int first_divergence_step = -1; double max_diff = 0; int steps = 0; };
Agreement lockstep_agreement(const CrowdParams& p, int n, double steps, double tol);
// Bidirectional corridor with periodic boundary: speed as a function of density.
std::vector<CorridorRow> run_corridor(bool use_rvo2, const YamlNode& cfg, const CrowdParams& p);

// Reads the "crowd:" section of a config into engine parameters.
CrowdParams read_crowd_params(const YamlNode& crowd);

// Entry point used by `crowdless validate configs/validation_*.yaml`.
int validate_main(const YamlNode& cfg, const std::string& out_dir);

}  // namespace cm
