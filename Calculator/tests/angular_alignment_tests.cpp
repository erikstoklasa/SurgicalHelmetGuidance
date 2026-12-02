#include "calculator/angular_alignment.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <string_view>

namespace {

using namespace calculator;

constexpr double pi = std::numbers::pi_v<double>;
constexpr Quaternion identity{0.0, 0.0, 0.0, 1.0};
int failures = 0;

void check(bool condition, std::string_view description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        ++failures;
    }
}

void expect_angle(const AngularResult& result, double expected,
                  std::string_view description, double epsilon = 1e-12) {
    check(result.status == AngularStatus::Ok && result.measurement.has_value(), description);
    if (result.measurement) {
        check(std::isfinite(result.measurement->error_radians) &&
                  std::abs(result.measurement->error_radians - expected) <= epsilon,
              description);
    }
}

void expect_unavailable(const AngularResult& result, AngularStatus status,
                        std::string_view description) {
    check(result.status == status, description);
    check(!result.measurement, "unavailable result contains no measurement or alignment flag");
}

struct Fixture {
    std::array<RigidBodyOrientation, 2> bodies{{
        {17, identity, true},
        {42, identity, true},
    }};
    AngularConfiguration configuration{
        .revision = 7,
        .tool_tracking_id = 17,
        .target_tracking_id = 42,
        .tool_axis_local = {0.0, 0.0, 1.0},
        .reference_direction_target_local = {0.0, 0.0, 1.0},
        .tolerance_radians = pi / 90.0,
    };

    TrackingFrameView frame() const {
        return {266, 2.25, bodies};
    }

    AngularResult evaluate() const {
        return evaluate_angular_alignment(frame(), configuration);
    }
};

Quaternion compose(Quaternion a, Quaternion b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

void geometry_cases() {
    Fixture fixture;
    const auto aligned = fixture.evaluate();
    expect_angle(aligned, 0.0, "identity poses and matching axes are aligned");
    check(aligned.measurement && aligned.measurement->aligned, "zero error is aligned");

    fixture.bodies[0].orientation = {std::sin(pi / 4.0), 0.0, 0.0, std::cos(pi / 4.0)};
    auto result = fixture.evaluate();
    expect_angle(result, pi / 2.0, "90 degree tool rotation gives 90 degree deviation");
    check(result.measurement && !result.measurement->aligned, "large error is not aligned");

    fixture.bodies[0].orientation = {1.0, 0.0, 0.0, 0.0};
    expect_angle(fixture.evaluate(), pi, "opposite tool direction gives 180 degree deviation");

    fixture.bodies[0].orientation = {0.0, std::sin(pi / 8.0), 0.0, std::cos(pi / 8.0)};
    expect_angle(fixture.evaluate(), pi / 4.0, "45 degree tool rotation gives 45 degree deviation");

    fixture.bodies[0].orientation = identity;
    fixture.bodies[1].orientation = {0.0, std::sin(pi / 8.0), 0.0, std::cos(pi / 8.0)};
    expect_angle(fixture.evaluate(), pi / 4.0, "reference direction follows the Target orientation");

    fixture = Fixture{};
    fixture.configuration.tool_axis_local = {1.0, 0.0, 0.0};
    fixture.configuration.reference_direction_target_local = {0.0, 1.0, 0.0};
    expect_angle(fixture.evaluate(), pi / 2.0, "local axes come from configuration, not a hardcoded axis");
    fixture.bodies[0].orientation = {0.0, 0.0, std::sin(pi / 4.0), std::cos(pi / 4.0)};
    expect_angle(fixture.evaluate(), 0.0, "XYZW active rotation maps the configured X axis onto Y");

    fixture = Fixture{};
    fixture.bodies[0].orientation = {0.0, 0.0, std::sin(0.7), std::cos(0.7)};
    expect_angle(fixture.evaluate(), 0.0, "twist about the tool axis does not change axis alignment");

    const double small_angle = 1e-10;
    fixture.bodies[0].orientation = {std::sin(small_angle / 2.0), 0.0, 0.0,
                                    std::cos(small_angle / 2.0)};
    expect_angle(fixture.evaluate(), small_angle, "very small angular errors retain precision", 1e-20);
    fixture.bodies[0].orientation = {std::sin((pi - small_angle) / 2.0), 0.0, 0.0,
                                    std::cos((pi - small_angle) / 2.0)};
    expect_angle(fixture.evaluate(), pi - small_angle, "near-opposite axes retain precision");
}

void invariance_cases() {
    Fixture fixture;
    fixture.bodies[0].orientation = {std::sin(pi / 12.0), 0.0, 0.0, std::cos(pi / 12.0)};
    fixture.bodies[1].orientation = {0.0, std::sin(pi / 8.0), 0.0, std::cos(pi / 8.0)};
    const double expected = std::acos(std::cos(pi / 6.0) * std::cos(pi / 4.0));
    expect_angle(fixture.evaluate(), expected, "different tool and Target rotations produce the expected angle");

    const Quaternion world_rotation{0.5, 0.5, 0.5, 0.5};
    for (auto& body : fixture.bodies) {
        body.orientation = compose(world_rotation, body.orientation);
    }
    expect_angle(fixture.evaluate(), expected, "common world rotation preserves relative alignment");
    for (auto& body : fixture.bodies) {
        auto& q = body.orientation;
        q = {-q.x, -q.y, -q.z, -q.w};
        expect_angle(fixture.evaluate(), expected, "q and negative q represent the same orientation");
    }

    fixture = Fixture{};
    fixture.bodies[0].orientation = {1.0, 1.0, 0.0, 1.0};
    fixture.bodies[1].orientation = {0.0, 1.0, -1.0, 1.0};
    const auto original = fixture.evaluate();
    check(original.measurement.has_value(), "finite nonzero quaternions can be normalized");
    if (original.measurement) {
        for (const double scale : {1e-300, 1e300}) {
            Fixture scaled = fixture;
            for (auto& body : scaled.bodies) {
                auto& q = body.orientation;
                q = {q.x * scale, q.y * scale, q.z * scale, q.w * scale};
            }
            scaled.configuration.tool_axis_local = {0.0, 0.0, 3.0 * scale};
            scaled.configuration.reference_direction_target_local = {0.0, 0.0, scale};
            expect_angle(scaled.evaluate(), original.measurement->error_radians,
                         "finite vector/quaternion rescaling preserves direction without overflow");
        }
    }
    check(fixture.bodies[0].orientation.x == 1.0 && fixture.bodies[0].orientation.w == 1.0,
          "normalization leaves caller-owned poses unchanged");
}

void tolerance_cases() {
    Fixture fixture;
    fixture.configuration.tool_axis_local = {1.0, 0.0, 0.0};
    fixture.configuration.reference_direction_target_local = {0.0, 1.0, 0.0};
    fixture.configuration.tolerance_radians = pi / 2.0;
    auto result = fixture.evaluate();
    check(result.measurement && result.measurement->aligned, "tolerance boundary is inclusive");
    fixture.configuration.tolerance_radians = std::nextafter(pi / 2.0, 0.0);
    result = fixture.evaluate();
    check(result.measurement && !result.measurement->aligned, "error above tolerance is not aligned");

    fixture = Fixture{};
    fixture.configuration.tolerance_radians = 0.0;
    result = fixture.evaluate();
    check(result.measurement && result.measurement->aligned, "explicit zero tolerance accepts exact alignment");
    fixture.configuration.tolerance_radians = pi;
    fixture.bodies[0].orientation = {1.0, 0.0, 0.0, 0.0};
    result = fixture.evaluate();
    check(result.measurement && result.measurement->aligned, "explicit pi tolerance includes opposite axes");
}

void invalid_configuration_cases() {
    const Fixture fixture;
    auto configuration = fixture.configuration;
    configuration.tool_tracking_id.reset();
    expect_unavailable(evaluate_angular_alignment(fixture.frame(), configuration),
                       AngularStatus::InvalidConfiguration, "tool tracking ID must be supplied");
    configuration = fixture.configuration;
    configuration.target_tracking_id.reset();
    expect_unavailable(evaluate_angular_alignment(fixture.frame(), configuration),
                       AngularStatus::InvalidConfiguration, "Target tracking ID must be supplied");
    configuration = fixture.configuration;
    configuration.target_tracking_id = configuration.tool_tracking_id;
    expect_unavailable(evaluate_angular_alignment(fixture.frame(), configuration),
                       AngularStatus::InvalidConfiguration, "tool and Target require distinct tracking IDs");

    configuration = fixture.configuration;
    configuration.tolerance_radians.reset();
    expect_unavailable(evaluate_angular_alignment(fixture.frame(), configuration),
                       AngularStatus::InvalidConfiguration, "tolerance has no implicit study default");
    for (const double tolerance : {-1.0, pi + 0.01,
                                   std::numeric_limits<double>::quiet_NaN(),
                                   std::numeric_limits<double>::infinity()}) {
        configuration = fixture.configuration;
        configuration.tolerance_radians = tolerance;
        expect_unavailable(evaluate_angular_alignment(fixture.frame(), configuration),
                           AngularStatus::InvalidConfiguration, "tolerance must be finite and in [0, pi]");
    }

    for (const Vec3 axis : {Vec3{}, Vec3{std::numeric_limits<double>::quiet_NaN(), 0.0, 1.0},
                            Vec3{0.0, std::numeric_limits<double>::infinity(), 1.0}}) {
        configuration = fixture.configuration;
        configuration.tool_axis_local = axis;
        expect_unavailable(evaluate_angular_alignment(fixture.frame(), configuration),
                           AngularStatus::InvalidConfiguration, "tool axis must be finite and nonzero");
        configuration = fixture.configuration;
        configuration.reference_direction_target_local = axis;
        expect_unavailable(evaluate_angular_alignment(fixture.frame(), configuration),
                           AngularStatus::InvalidConfiguration, "reference direction must be finite and nonzero");
    }
    expect_unavailable(evaluate_angular_alignment(fixture.frame(), AngularConfiguration{}),
                       AngularStatus::InvalidConfiguration, "default configuration cannot produce guidance");
}

void invalid_frame_cases() {
    Fixture fixture;
    auto frame = fixture.frame();
    frame.rigid_bodies = {};
    expect_unavailable(evaluate_angular_alignment(frame, fixture.configuration),
                       AngularStatus::MissingTool, "empty frame does not produce an aligned result");
    frame.rigid_bodies = std::span(fixture.bodies).subspan(1);
    expect_unavailable(evaluate_angular_alignment(frame, fixture.configuration),
                       AngularStatus::MissingTool, "configured tool must be present");
    frame.rigid_bodies = std::span(fixture.bodies).first(1);
    expect_unavailable(evaluate_angular_alignment(frame, fixture.configuration),
                       AngularStatus::MissingTarget, "configured Target must be present");

    for (std::size_t duplicate = 0; duplicate < fixture.bodies.size(); ++duplicate) {
        const std::array bodies{fixture.bodies[0], fixture.bodies[1], fixture.bodies[duplicate]};
        frame.rigid_bodies = bodies;
        expect_unavailable(evaluate_angular_alignment(frame, fixture.configuration),
                           AngularStatus::DuplicateTrackingId, "configured tracking IDs cannot be ambiguous");
    }

    fixture.bodies[0].tracking_valid = false;
    expect_unavailable(fixture.evaluate(), AngularStatus::ToolNotTracked, "invalid tool tracking suppresses measurement");
    fixture = Fixture{};
    fixture.bodies[1].tracking_valid = false;
    expect_unavailable(fixture.evaluate(), AngularStatus::TargetNotTracked, "invalid Target tracking suppresses measurement");

    for (const Quaternion orientation : {
             Quaternion{},
             Quaternion{0.0, 0.0, 0.0, std::numeric_limits<double>::quiet_NaN()},
             Quaternion{0.0, std::numeric_limits<double>::infinity(), 0.0, 1.0}}) {
        fixture = Fixture{};
        fixture.bodies[0].orientation = orientation;
        expect_unavailable(fixture.evaluate(), AngularStatus::InvalidToolOrientation,
                           "invalid tool quaternion is not replaced with identity");
        fixture = Fixture{};
        fixture.bodies[1].orientation = orientation;
        expect_unavailable(fixture.evaluate(), AngularStatus::InvalidTargetOrientation,
                           "invalid Target quaternion is not replaced with identity");
    }

    fixture = Fixture{};
    for (const double timestamp : {std::numeric_limits<double>::quiet_NaN(),
                                   std::numeric_limits<double>::infinity()}) {
        frame = fixture.frame();
        frame.timestamp_seconds = timestamp;
        expect_unavailable(evaluate_angular_alignment(frame, fixture.configuration),
                           AngularStatus::InvalidFrame, "a supplied timestamp must be finite");
    }
}

void metadata_and_mapping_cases() {
    Fixture fixture;
    auto result = fixture.evaluate();
    check(result.frame_number == 266 && result.timestamp_seconds == 2.25 &&
              result.configuration_revision == 7,
          "result identifies its source frame, time and configuration revision");
    fixture.configuration.revision = 8;
    fixture.bodies[0].tracking_valid = false;
    result = fixture.evaluate();
    check(result.frame_number == 266 && result.timestamp_seconds == 2.25 &&
              result.configuration_revision == 8 && !result.measurement,
          "unavailable result still identifies the attempted configuration and frame");

    fixture = Fixture{};
    auto frame = fixture.frame();
    frame.timestamp_seconds.reset();
    result = evaluate_angular_alignment(frame, fixture.configuration);
    expect_angle(result, 0.0, "stateless geometry can be evaluated without a source clock");
    check(!result.timestamp_seconds, "unknown source time is not fabricated");

    const std::array reordered{RigidBodyOrientation{1, {}, false},
                               fixture.bodies[1], fixture.bodies[0]};
    frame.rigid_bodies = reordered;
    expect_angle(evaluate_angular_alignment(frame, fixture.configuration), 0.0,
                 "lookup uses configured tracking IDs, not body order or ID 1");

    fixture.bodies[0].tracking_id = 0;
    fixture.configuration.tool_tracking_id = 0;
    expect_angle(fixture.evaluate(), 0.0, "explicit ID zero is distinct from an unspecified ID");

    const AngularResult not_evaluated;
    check(not_evaluated.status == AngularStatus::NotEvaluated && !not_evaluated.measurement,
          "default result does not imply a successful alignment");
    check(!RigidBodyOrientation{}.tracking_valid, "new samples require explicit tracking validity");
}

}

int main() {
    geometry_cases();
    invariance_cases();
    tolerance_cases();
    invalid_configuration_cases();
    invalid_frame_cases();
    metadata_and_mapping_cases();
    if (failures != 0) {
        std::cerr << failures << " checks failed\n";
        return 1;
    }
    std::cout << "Angular alignment geometry, invariance, configuration, validity and provenance checks passed\n";
    return 0;
}
