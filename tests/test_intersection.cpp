#include "simulation.hpp"

#include <iostream>
#include <string>

namespace {

bool require(bool condition, const std::string &message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
  }
  return condition;
}

bool requireSafety(const smart::SimulationResult &result) {
  const auto &m = result.metrics;
  bool ok = true;
  ok &= require(m.pedestrianRedViolations == 0, "vulnerable user crossed on red");
  ok &= require(m.carRedViolations == 0, "car crossed its stop line on red");
  ok &= require(m.forbiddenAreaViolations == 0, "vulnerable user left a marked crossing");
  ok &= require(m.vulnerableOverlaps == 0, "pedestrian/bicycle overlap detected");
  ok &= require(m.carOverlaps == 0, "vehicle overlap detected");
  ok &= require(m.carVulnerableOverlaps == 0, "vehicle-vulnerable-user overlap detected");
  return ok;
}

} // namespace

int main(int argc, char **argv) {
  const std::string scenario = argc > 1 ? argv[1] : "mixed";

  if (scenario == "signals") {
    bool ok = true;
    bool sawNorthSouth = false, sawEastWest = false, sawVulnerable = false;
    bool sawAllRed = false;
    for (int tick = 0; tick < 11200; ++tick) {
      const float time = static_cast<float>(tick) * 0.01F;
      const smart::SignalState state = smart::signalStateAt(time);
      const int greenCount = static_cast<int>(state.northSouth) +
                             static_cast<int>(state.eastWest) +
                             static_cast<int>(state.vulnerable);
      ok &= require(greenCount <= 1, "pedestrian and vehicle greens overlap");
      sawNorthSouth |= state.northSouth;
      sawEastWest |= state.eastWest;
      sawVulnerable |= state.vulnerable;
      sawAllRed |= greenCount == 0;
    }
    ok &= require(sawNorthSouth && sawEastWest && sawVulnerable,
                  "one of the three signal phases was never active");
    ok &= require(sawAllRed, "no all-red clearance interval was observed");
    if (ok) {
      std::cout << "PASS signals: vehicle and pedestrian phases are exclusive\n";
    }
    return ok ? 0 : 1;
  }

  smart::SimulationConfig config;
  config.csvPath.clear();
  config.seed = 20261127U;

  if (scenario == "mixed") {
    config.walkers = 48;
    config.cars = 16;
    config.steps = 900;
  } else if (scenario == "turns") {
    config.walkers = 0;
    config.cars = 12;
    config.steps = 1500;
  } else if (scenario == "vulnerable") {
    config.walkers = 64;
    config.cars = 8;
    config.steps = 1000;
  } else if (scenario == "completion") {
    config.walkers = 48;
    config.cars = 20;
    config.steps = 5000;
    config.stopWhenComplete = true;
  } else {
    std::cerr << "Unknown scenario: " << scenario << '\n';
    return 2;
  }

  const smart::SimulationResult result = smart::runSimulation(config, nullptr);
  bool ok = requireSafety(result);
  ok &= require(result.metrics.completedCars > 0 || config.cars == 0,
                "no vehicle completed its route");
  ok &= require(result.metrics.completedPeople > 0 || config.walkers == 0,
                "no pedestrian or bicycle completed its route");

  if (scenario == "turns") {
    ok &= require(result.metrics.completedStraight > 0, "no straight route completed");
    ok &= require(result.metrics.completedRight > 0, "no right turn completed");
    ok &= require(result.metrics.completedLeft > 0, "no left turn completed");
  }
  if (scenario == "completion") {
    ok &= require(result.metrics.completedCars == config.cars,
                  "not every car completed its route");
    ok &= require(result.metrics.completedPeople == config.walkers,
                  "not every pedestrian/bicycle completed its route");
    ok &= require(result.actualSteps < config.steps,
                  "simulation did not stop automatically after completion");
  }

  if (ok) {
    std::cout << "PASS " << scenario << ": cars=" << result.metrics.completedCars
              << ", vulnerable_users=" << result.metrics.completedPeople << '\n';
  }
  return ok ? 0 : 1;
}
