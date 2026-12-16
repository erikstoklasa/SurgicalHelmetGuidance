#pragma once

#include "calculator/angular_alignment.hpp"

#include <vector>

namespace calculator {

struct TrackedRigidBody {
    TrackingId tracking_id = 0;
    Vec3 position_m;
    Quaternion orientation;
    double mean_error_m = 0.0;
    bool tracking_valid = false;
};

struct TrackingFrame {
    std::int32_t frame_number = 0;
    double timestamp_seconds = 0.0;
    std::vector<TrackedRigidBody> rigid_bodies;
};

void validate_tracking_frame(const TrackingFrame& frame);

}
