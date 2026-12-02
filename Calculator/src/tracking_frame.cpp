#include "calculator/tracking_frame.hpp"

#include <cmath>
#include <stdexcept>
#include <unordered_set>

namespace calculator {

void validate_tracking_frame(const TrackingFrame& frame) {
    if (frame.frame_number < 0 || !std::isfinite(frame.timestamp_seconds) ||
        frame.timestamp_seconds < 0.0) {
        throw std::runtime_error("invalid tracking frame number or timestamp");
    }
    std::unordered_set<TrackingId> ids;
    for (const auto& body : frame.rigid_bodies) {
        if (!ids.insert(body.tracking_id).second) {
            throw std::runtime_error("duplicate tracking ID in frame");
        }
        for (double value : {body.position_m.x, body.position_m.y, body.position_m.z,
                             body.orientation.x, body.orientation.y, body.orientation.z,
                             body.orientation.w, body.mean_error_m}) {
            if (!std::isfinite(value)) {
                throw std::runtime_error("nonfinite value in tracking frame");
            }
        }
        if (body.mean_error_m < 0.0) {
            throw std::runtime_error("negative mean tracking error");
        }
    }
}

}
