#include "travel_forecast.hpp"
#include <cmath>
#include <stdexcept>

namespace hpc {
TravelForecast forecast(double distance_m, double delay_s, double visit_s,
                        double deadline_s, const bg::SpeedDistribution& speed) {
    if (!(distance_m > 0 && delay_s >= 0 && visit_s >= 0 && deadline_s >= 0 &&
          speed.minimum_mps > 0 && speed.minimum_mps <= speed.mean_mps &&
          speed.mean_mps <= speed.maximum_mps && speed.standard_deviation_mps >= 0) ||
        !std::isfinite(distance_m + delay_s + visit_s + deadline_s +
                       speed.maximum_mps + speed.standard_deviation_mps))
        throw std::invalid_argument("invalid travel forecast inputs");

    const auto probability = [&](double available) {
        if (available < distance_m / speed.maximum_mps) return 1.0;
        if (available >= distance_m / speed.minimum_mps) return 0.0;
        if (speed.standard_deviation_mps == 0)
            return available < distance_m / speed.mean_mps ? 1.0 : 0.0;
        const double threshold = distance_m / available;
        return 0.5 * std::erfc((speed.mean_mps - threshold) /
                               (std::sqrt(2.0) * speed.standard_deviation_mps));
    };
    return {distance_m / speed.mean_mps + delay_s, visit_s,
            probability(deadline_s - delay_s), probability(deadline_s - delay_s - visit_s)};
}
} // namespace hpc
