#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace calculator {

using TrackingId = std::int32_t;

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

// Hamilton XYZW quaternion: body-local to tracking frame.
struct Quaternion {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 0.0;
};

struct RigidBodyOrientation {
    TrackingId tracking_id = 0;
    Quaternion orientation;
    bool tracking_valid = false;
};

struct TrackingFrameView {
    std::int32_t frame_number = 0;
    std::optional<double> timestamp_seconds;
    std::span<const RigidBodyOrientation> rigid_bodies;
};

struct AngularConfiguration {
    std::uint64_t revision = 0;
    std::optional<TrackingId> tool_tracking_id;
    std::optional<TrackingId> target_tracking_id;
    Vec3 tool_axis_local;
    Vec3 reference_direction_target_local;
    std::optional<double> tolerance_radians;
};

enum class AngularStatus {
    NotEvaluated,
    Ok,
    InvalidConfiguration,
    InvalidFrame,
    MissingTool,
    MissingTarget,
    DuplicateTrackingId,
    ToolNotTracked,
    TargetNotTracked,
    InvalidToolOrientation,
    InvalidTargetOrientation,
};

struct AngularMeasurement {
    // Directed-axis angle in [0, pi].
    double error_radians = 0.0;
    bool aligned = false;
};

struct AngularResult {
    AngularStatus status = AngularStatus::NotEvaluated;
    std::int32_t frame_number = 0;
    std::optional<double> timestamp_seconds;
    std::uint64_t configuration_revision = 0;
    std::optional<AngularMeasurement> measurement;
};

[[nodiscard]] AngularResult evaluate_angular_alignment(
    const TrackingFrameView& frame,
    const AngularConfiguration& configuration) noexcept;

}
