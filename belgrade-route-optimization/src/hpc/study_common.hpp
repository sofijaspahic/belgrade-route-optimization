std::ofstream csv(const fs::path& path, const std::string& header) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot create " + path.string());
    out.precision(17);
    out << header << '\n';
    return out;
}

struct Tour {
    std::string id;
    bg::TouristItineraryConfig itinerary;
    double deadline;
};
Tour read_tour(const cm::YamlNode& config, const bg::BelgradeConfig& base, const std::string& id) {
    auto route = base.tourist_itinerary;
    const auto& t = config["tours"][id];
    route.start_name = t["start"].str("");
    route.end_name = t["end"].str("");
    route.attraction_names = t["stops"].strs();
    return {id, route, t["deadline_s"].num(0)};
}
