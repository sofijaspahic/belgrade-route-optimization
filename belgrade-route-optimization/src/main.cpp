#include "simulation.hpp"

#include <exception>
#include <iostream>
#include <string>

int main(int argc, char **argv) {
  smart::SimulationConfig config;
  config.stopWhenComplete = true;

  try {
    config.walkers = argc > 1 ? std::stoi(argv[1]) : config.walkers;
    config.cars = argc > 2 ? std::stoi(argv[2]) : config.cars;
    config.steps = argc > 3 ? std::stoi(argv[3]) : config.steps;
    config.seed = argc > 4 ? static_cast<unsigned>(std::stoul(argv[4])) : config.seed;
  } catch (const std::exception &) {
    std::cerr << "Usage: smart_belgrade [pedestrians_and_bikes:0..3000] "
                 "[cars:0..1000] [max_steps:1..20000] [seed]\n";
    return 1;
  }

  if (config.walkers < 0 || config.cars < 0 || config.walkers > 3000 ||
      config.cars > 1000 || config.steps < 1 || config.steps > 20000) {
    std::cerr << "Usage: smart_belgrade [pedestrians_and_bikes:0..3000] "
                 "[cars:0..1000] [max_steps:1..20000] [seed]\n";
    return 1;
  }

  try {
    const smart::SimulationResult result = smart::runSimulation(config, &std::cout);
    if (!result.safe()) {
      return 2;
    }
    if (result.metrics.completedPeople != config.walkers ||
        result.metrics.completedCars != config.cars) {
      std::cerr << "Maximum duration reached before every participant completed.\n";
      return 3;
    }
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "Simulation failed: " << error.what() << '\n';
    return 1;
  }
}
