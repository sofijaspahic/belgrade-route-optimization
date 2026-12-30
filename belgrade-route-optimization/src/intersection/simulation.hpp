#pragma once

#include <iosfwd>
#include <string>

namespace smart {

struct SimulationConfig {
  int walkers = 48;
  int cars = 20;
  int steps = 5000;
  unsigned seed = 42U;
  float timeStep = 0.15F;
  int csvStride = 5;
  bool stopWhenComplete = false;
  std::string csvPath = "trajectories.csv";
};

struct SignalState {
  bool northSouth = false;
  bool eastWest = false;
  bool vulnerable = false;
};

struct SafetyMetrics {
  int completedPeople = 0;
  int completedCars = 0;
  int completedStraight = 0;
  int completedRight = 0;
  int completedLeft = 0;
  int pedestrianRedViolations = 0;
  int carRedViolations = 0;
  int forbiddenAreaViolations = 0;
  int vulnerableOverlaps = 0;
  int carOverlaps = 0;
  int carVulnerableOverlaps = 0;
  float minimumVulnerableClearance = 1.0e9F;
};

struct SimulationResult {
  SafetyMetrics metrics;
  int actualSteps = 0;
  float simulatedSeconds = 0.0F;

  bool safe() const;
};

SimulationResult runSimulation(const SimulationConfig &config,
                               std::ostream *log = nullptr);
SignalState signalStateAt(float timeSeconds);

} // namespace smart
