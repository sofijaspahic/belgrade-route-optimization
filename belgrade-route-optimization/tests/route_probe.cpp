#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "belgrade_sim.hpp"

namespace {

bg::Mode parse_mode(const std::string& value) {
    if (value == "car") return bg::Mode::Car;
    if (value == "bicycle") return bg::Mode::Bicycle;
    if (value == "pedestrian") return bg::Mode::Pedestrian;
    throw std::invalid_argument("mode must be car, bicycle or pedestrian");
}

bg::RoutePreference parse_preference(const std::string& value) {
    if (value == "distance") return bg::RoutePreference::ShortestDistance;
    if (value == "time") return bg::RoutePreference::ShortestTime;
    if (value == "congestion") return bg::RoutePreference::CongestionAwareTime;
    throw std::invalid_argument("preference must be distance, time or congestion");
}

void parse_closed(const std::string& value, bg::RouteRequest& request) {
    std::stringstream input(value);
    std::string cell;
    while (std::getline(input, cell, ','))
        if (!cell.empty()) request.closed_edges.insert(std::stoi(cell));
}

void parse_delays(const std::string& value, bg::RouteRequest& request) {
    std::stringstream input(value);
    std::string item;
    while (std::getline(input, item, ',')) {
        if (item.empty()) continue;
        std::stringstream fields(item);
        std::string edge, delay, samples;
        if (!std::getline(fields, edge, ':') || !std::getline(fields, delay, ':') ||
            !std::getline(fields, samples, ':'))
            throw std::invalid_argument("delay must be edge:mean_seconds:samples");
        request.observed_delays[std::stoi(edge)] = {std::stod(delay), std::stoi(samples)};
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 6) {
            std::cerr << "usage: route_probe DATA SOURCE TARGET MODE distance|time|congestion "
                         "[--closed IDS] [--delays EDGE:DELAY:SAMPLES] "
                         "[--metrics CSV --from S --to S]\n";
            return 2;
        }
        bg::BelgradeNetwork network;
        network.load(argv[1]);
        bg::RouteRequest request;
        request.source_node = std::stoi(argv[2]);
        request.target_node = std::stoi(argv[3]);
        request.mode = parse_mode(argv[4]);
        request.preference = parse_preference(argv[5]);
        std::string metrics;
        double from = -1.0e30, to = 1.0e30;
        for (int i = 6; i < argc; ++i) {
            const std::string option = argv[i];
            if (i + 1 >= argc) throw std::invalid_argument("missing option value: " + option);
            const std::string value = argv[++i];
            if (option == "--closed") parse_closed(value, request);
            else if (option == "--delays") parse_delays(value, request);
            else if (option == "--metrics") metrics = value;
            else if (option == "--from") from = std::stod(value);
            else if (option == "--to") to = std::stod(value);
            else throw std::invalid_argument("unknown option: " + option);
        }
        if (!metrics.empty())
            request.observed_delays = bg::load_congestion_delays(metrics, request.mode, from, to);
        const bg::RoutePlan route = network.request_route(request);
        std::cout << std::setprecision(12) << "found=" << route.found() << ";edges=";
        for (size_t i = 0; i < route.edge_ids.size(); ++i) {
            if (i) std::cout << ',';
            std::cout << route.edge_ids[i];
        }
        std::cout << ";length_m=" << route.length_m
                  << ";free_flow_s=" << route.free_flow_seconds
                  << ";estimated_s=" << route.estimated_travel_seconds << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
