#pragma once
#include "belgrade_sim.hpp"

namespace hpc {

struct TravelForecast {
    double travel_s;
    double visit_s;
    double p_late_travel;
    double p_late_with_visits;
};

// Fixed itinerary, with a common walking speed per tourist. Delay is the
// additive cost of the planned path, independent of the tourist's speed.
TravelForecast forecast(double distance_m, double delay_s, double visit_s,
                        double deadline_s, const bg::SpeedDistribution& speed);

} // namespace hpc
