#pragma once
#include "belgrade_sim.hpp"
#include "yaml.hpp"
#include <cmath>
#include <stdexcept>

namespace hpc {
inline bg::BelgradeConfig read_base(const cm::YamlNode& yaml) {
    bg::BelgradeConfig cfg;
    cfg.data_dir = yaml.at("data.belgrade").str("");
    cfg.attractions_path = yaml.at("data.attractions").str("");
    cfg.dt = yaml.at("simulation.time_step_seconds").num(0.25);
    const double duration = yaml.at("simulation.duration_seconds").num(0);
    if (!(cfg.dt >= 0.05 && cfg.dt <= 0.5 && duration > 0 && duration / cfg.dt <= 1e8))
        throw std::invalid_argument("invalid time step or duration");
    cfg.steps = static_cast<int>(std::ceil(duration / cfg.dt));
    cfg.center_lat = yaml.at("belgrade.center_lat").num(0);
    cfg.center_lon = yaml.at("belgrade.center_lon").num(0);
    cfg.center_radius_m = yaml.at("belgrade.center_radius_m").num(0);
    cfg.route_templates_per_mode = yaml.at("belgrade.route_templates_per_mode").integer(24);
    cfg.congestion_snapshot_interval_s = yaml.at("metrics.snapshot_interval_seconds").num(60);
    const auto& pop = yaml["population"];
    cfg.cars = pop["cars"].integer(0);
    cfg.bicycles = pop["bicycles"].integer(0);
    cfg.pedestrians = pop["pedestrians"].integer(0);
    cfg.tourists = pop["tourists"].integer(0);
    const char* modes[] = {"cars", "bicycles", "pedestrians", "tourists"};
    for (int i = 0; i < 4; ++i)
        cfg.arrival_rates_per_minute[i] = pop["arrival_rates_per_minute"][modes[i]].num(0);
    const auto& speed = pop["speed_mps"]["tourists"];
    auto& tourist = cfg.speeds[3];
    tourist.mean_mps = speed["mean"].num(tourist.mean_mps);
    tourist.standard_deviation_mps = speed["stddev"].num(tourist.standard_deviation_mps);
    tourist.minimum_mps = speed["min"].num(tourist.minimum_mps);
    tourist.maximum_mps = speed["max"].num(tourist.maximum_mps);
    if (!(tourist.minimum_mps >= 0.1 && tourist.minimum_mps <= tourist.mean_mps &&
          tourist.mean_mps <= tourist.maximum_mps && std::isfinite(tourist.maximum_mps) &&
          std::isfinite(tourist.standard_deviation_mps) && tourist.standard_deviation_mps >= 0))
        throw std::invalid_argument("invalid tourist speed distribution");
    cfg.tourist_itinerary.walking_speed_mps = tourist.mean_mps;
    const auto& itinerary = yaml["tourist_itinerary"];
    auto& route = cfg.tourist_itinerary;
    route.start_name = itinerary["start"].str("");
    route.end_name = itinerary["end"].str("");
    route.attraction_names = itinerary["attractions"].strs();
    route.default_visit_seconds = itinerary["visit_duration_seconds"].num(-1);
    if (route.default_visit_seconds < 0 || !std::isfinite(route.default_visit_seconds))
        throw std::invalid_argument("set a nonnegative visit_duration_seconds for the forecast");
    if (pop["mode"].str("") != "dynamic" || itinerary["mode"].str("") != "walking" ||
        itinerary["order"].str("") != "predefined" || itinerary["preference"].str("") != "shortest_distance" ||
        cfg.tourists < 1 || cfg.pedestrians < 1 || cfg.congestion_snapshot_interval_s <= 0)
        throw std::invalid_argument("expected a dynamic walking campaign with tourists and snapshots");
    return cfg;
}

} // namespace hpc
