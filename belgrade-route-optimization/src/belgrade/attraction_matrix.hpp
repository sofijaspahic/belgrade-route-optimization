#pragma once
#include "belgrade_sim.hpp"
#include <filesystem>

namespace bg {
struct MatrixValues {
    std::vector<std::string> places;
    std::vector<std::vector<double>> seconds;
};
struct MatrixReport {
    std::size_t places, routes;
    int missing;
    double route_seconds;
    double write_seconds = 0;
};
MatrixReport write_attraction_matrix(const BelgradeNetwork& network, const RouteRequest& base,
                                     const std::string& catalog, const std::filesystem::path& out_path,
                                     bool profile = false, MatrixValues* values = nullptr,
                                     bool share_costs = false);
}
