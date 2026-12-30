#include "attraction_matrix.hpp"
#include <algorithm>
#include <limits>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

bg::MatrixReport bg::write_attraction_matrix(const BelgradeNetwork& network, const RouteRequest& base,
                                             const std::string& catalog, const std::filesystem::path& out_path,
                                             bool profile, MatrixValues* values, bool share_costs) {
    if (!values && out_path.empty()) throw std::invalid_argument("missing matrix destination");
    using namespace cm;
    const auto mode = base.mode;
    struct Place { std::string id, name; int node; double snap_m; };
    std::vector<Place> places;
    std::ifstream input(catalog);
    if (!input) throw std::runtime_error("cannot open " + catalog);
    std::string line;
    std::getline(input, line);
    const Projection projection;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> cells;
        std::stringstream row(line);
        for (std::string cell; std::getline(row, cell, ',');) cells.push_back(cell);
        if (cells.size() < 4) continue;
        const Vec2 point = projection.to_xy(std::stod(cells[2]), std::stod(cells[3]));
        const int node = network.nearest_node(point, mode, 500.0, true);
        if (node < 0) {
            std::printf("attraction %s skipped: no connected node within 500 m\n", cells[1].c_str());
            continue;
        }
        places.push_back({cells[0], cells[1], node, norm(network.node(node).position - point)});
    }
    if (places.size() < 2) throw std::runtime_error("matrix needs at least two reachable attractions");

    std::vector<std::pair<int, int>> pairs;
    for (int a = 0; a < static_cast<int>(places.size()); ++a)
        for (int b = 0; b < static_cast<int>(places.size()); ++b)
            if (a != b) pairs.push_back({a, b});
    std::vector<bg::RoutePlan> plans(pairs.size());
    const auto route_start = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(dynamic, 1)
    for (int k = 0; k < static_cast<int>(pairs.size()); ++k) {
        const int source = places[pairs[k].first].node, target = places[pairs[k].second].node;
        if (source == target) continue;
        if (share_costs) {
            plans[k] = network.request_route(base,source,target);
        } else {
            auto request = base;
            request.source_node = source;
            request.target_node = target;
            plans[k] = network.request_route(request);
        }
    }
    const double route_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - route_start).count();

    using Clock = std::chrono::steady_clock;
    int missing = 0;
    for (const auto& plan : plans) missing += !plan.found();
    if (values) {
        // Retain the CSV precision so optimizer inputs and ties do not change.
        values->places.clear();
        values->seconds.assign(places.size(),std::vector<double>(places.size(),0));
        for (const auto& place : places) {
            if (std::find(values->places.begin(),values->places.end(),place.name) != values->places.end())
                throw std::invalid_argument("direct matrix requires unique location names");
            values->places.push_back(place.name);
        }
        std::ostringstream text;
        text.precision(10);
        for (size_t k = 0; k < pairs.size(); ++k) {
            const auto [a,b] = pairs[k];
            if (!plans[k].found()) {
                values->seconds[a][b] = std::numeric_limits<double>::infinity();
                continue;
            }
            text.str("");
            text << plans[k].estimated_travel_seconds;
            values->seconds[a][b] = std::stod(text.str());
        }
    }
    if (out_path.empty()) return {places.size(), pairs.size(), missing, route_s};
    const auto write_start = profile ? Clock::now() : Clock::time_point{};
    if (!out_path.parent_path().empty()) std::filesystem::create_directories(out_path.parent_path());
    std::ofstream out(out_path);
    if (!out) throw std::runtime_error("cannot write " + out_path.string());
    out << "from_id,from_name,to_id,to_name,from_node,to_node,found,length_m,free_flow_s,estimated_s,edges,"
           "from_snap_m,to_snap_m\n";
    out.precision(10);
    for (size_t k = 0; k < pairs.size(); ++k) {
        const Place& a = places[static_cast<size_t>(pairs[k].first)];
        const Place& b = places[static_cast<size_t>(pairs[k].second)];
        const auto& plan = plans[k];
        out << a.id << ',' << a.name << ',' << b.id << ',' << b.name << ',' << a.node << ',' << b.node << ','
            << plan.found() << ',' << plan.length_m << ',' << plan.free_flow_seconds << ','
            << plan.estimated_travel_seconds << ',' << plan.edge_ids.size() << ',' << a.snap_m << ','
            << b.snap_m << '\n';
    }
    out.close();
    if (!out) throw std::runtime_error("cannot finish matrix " + out_path.string());
    return {places.size(), pairs.size(), missing, route_s,
            profile ? std::chrono::duration<double>(Clock::now() - write_start).count() : 0};
}
