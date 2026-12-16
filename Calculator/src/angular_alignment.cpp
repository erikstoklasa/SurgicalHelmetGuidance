#include "calculator/angular_alignment.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace calculator {
namespace {

bool normalize(Vec3 value, Vec3& unit) noexcept {
    if (!std::isfinite(value.x) || !std::isfinite(value.y) ||
        !std::isfinite(value.z)) {
        return false;
    }
    const double scale = std::max({std::abs(value.x), std::abs(value.y),
                                   std::abs(value.z)});
    if (scale == 0.0) {
        return false;
    }
    value = {value.x / scale, value.y / scale, value.z / scale};
    const double length = std::sqrt(value.x * value.x + value.y * value.y +
                                    value.z * value.z);
    unit = {value.x / length, value.y / length, value.z / length};
    return true;
}

bool normalize(Quaternion value, Quaternion& unit) noexcept {
    if (!std::isfinite(value.x) || !std::isfinite(value.y) ||
        !std::isfinite(value.z) || !std::isfinite(value.w)) {
        return false;
    }
    const double scale = std::max({std::abs(value.x), std::abs(value.y),
                                   std::abs(value.z), std::abs(value.w)});
    if (scale == 0.0) {
        return false;
    }
    value = {value.x / scale, value.y / scale, value.z / scale, value.w / scale};
    const double length = std::sqrt(value.x * value.x + value.y * value.y +
                                    value.z * value.z + value.w * value.w);
    unit = {value.x / length, value.y / length, value.z / length, value.w / length};
    return true;
}

Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}

Vec3 rotate(Quaternion unit, Vec3 vector) noexcept {
    const Vec3 imaginary{unit.x, unit.y, unit.z};
    const Vec3 uv = cross(imaginary, vector);
    const Vec3 uuv = cross(imaginary, uv);
    return {vector.x + 2.0 * (unit.w * uv.x + uuv.x),
            vector.y + 2.0 * (unit.w * uv.y + uuv.y),
            vector.z + 2.0 * (unit.w * uv.z + uuv.z)};
}

AngularResult unavailable(AngularStatus status, const TrackingFrameView& frame,
                          const AngularConfiguration& configuration) noexcept {
    return {status, frame.frame_number, frame.timestamp_seconds,
            configuration.revision, std::nullopt};
}

}

AngularResult evaluate_angular_alignment(
    const TrackingFrameView& frame,
    const AngularConfiguration& configuration) noexcept {
    Vec3 tool_axis;
    Vec3 reference_direction;
    if (!configuration.tool_tracking_id || !configuration.target_tracking_id ||
        *configuration.tool_tracking_id == *configuration.target_tracking_id ||
        !configuration.tolerance_radians ||
        !std::isfinite(*configuration.tolerance_radians) ||
        *configuration.tolerance_radians < 0.0 ||
        *configuration.tolerance_radians > std::numbers::pi_v<double> ||
        !normalize(configuration.tool_axis_local, tool_axis) ||
        !normalize(configuration.reference_direction_target_local, reference_direction)) {
        return unavailable(AngularStatus::InvalidConfiguration, frame, configuration);
    }
    if (frame.timestamp_seconds && !std::isfinite(*frame.timestamp_seconds)) {
        return unavailable(AngularStatus::InvalidFrame, frame, configuration);
    }

    const RigidBodyOrientation* tool = nullptr;
    const RigidBodyOrientation* target = nullptr;
    for (const auto& body : frame.rigid_bodies) {
        if (body.tracking_id == *configuration.tool_tracking_id) {
            if (tool) {
                return unavailable(AngularStatus::DuplicateTrackingId, frame, configuration);
            }
            tool = &body;
        } else if (body.tracking_id == *configuration.target_tracking_id) {
            if (target) {
                return unavailable(AngularStatus::DuplicateTrackingId, frame, configuration);
            }
            target = &body;
        }
    }
    if (!tool) {
        return unavailable(AngularStatus::MissingTool, frame, configuration);
    }
    if (!target) {
        return unavailable(AngularStatus::MissingTarget, frame, configuration);
    }
    if (!tool->tracking_valid) {
        return unavailable(AngularStatus::ToolNotTracked, frame, configuration);
    }
    if (!target->tracking_valid) {
        return unavailable(AngularStatus::TargetNotTracked, frame, configuration);
    }

    Quaternion tool_rotation;
    Quaternion target_rotation;
    if (!normalize(tool->orientation, tool_rotation)) {
        return unavailable(AngularStatus::InvalidToolOrientation, frame, configuration);
    }
    if (!normalize(target->orientation, target_rotation)) {
        return unavailable(AngularStatus::InvalidTargetOrientation, frame, configuration);
    }

    const Vec3 actual = rotate(tool_rotation, tool_axis);
    const Vec3 desired = rotate(target_rotation, reference_direction);
    const Vec3 perpendicular = cross(actual, desired);
    const double dot = actual.x * desired.x + actual.y * desired.y + actual.z * desired.z;
    const double error = std::atan2(
        std::hypot(perpendicular.x, perpendicular.y, perpendicular.z), dot);

    return {AngularStatus::Ok, frame.frame_number, frame.timestamp_seconds,
            configuration.revision,
            AngularMeasurement{error, error <= *configuration.tolerance_radians}};
}

}
