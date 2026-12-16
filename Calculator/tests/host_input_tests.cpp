#include "calculator/input_settings.hpp"
#include "calculator/tracking_csv.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

int failures = 0;

void check(bool condition, std::string_view description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        ++failures;
    }
}

template <typename F>
void rejects(F function, std::string_view description) {
    try {
        function();
        check(false, description);
    } catch (const std::runtime_error&) {
    }
}

void settings_cases() {
    std::istringstream input(
        "# mock settings\r\nexport INPUT_MODE=auto\r\nOPTITRACK_SERVER_IP=\r\n"
        "REPLAY_FILE=\"mock file.csv\" # relative to .env\n"
        "TOOL_TRACKING_ID=17\nTARGET_TRACKING_ID=42\nTOOL_AXIS_LOCAL=0, 0, +2\n"
        "REFERENCE_DIRECTION_TARGET_LOCAL='0,0,1'\nANGULAR_TOLERANCE_DEG=2\nCONFIGURATION_REVISION=8\n");
    const auto values = calculator::parse_env(input);
    const auto settings = calculator::settings_from_values(values, "/mock/config");
    check(settings.mode == calculator::InputMode::Auto && settings.network.server_ip.empty(),
          "blank network addresses allow explicit auto fallback");
    check(settings.replay_file == "/mock/config/mock file.csv", "replay path is relative to .env location");
    check(settings.angular_configuration && settings.angular_configuration->revision == 8 &&
          settings.angular_configuration->tool_axis_local.z == 2.0 &&
          std::abs(*settings.angular_configuration->tolerance_radians - std::numbers::pi / 90.0) < 1e-14,
          "explicit angular inputs preserve direction and convert degrees once");
    for (const auto& text : {"INPUT_MODE=auto\nINPUT_MODE=live\n", "OPTITRACK_SEVER_IP=1.2.3.4\n",
                             "INPUT_MODE\n", "REPLAY_FILE=\"unclosed\n", "REPLAY_FILE='a' trailing\n"}) {
        rejects([&] { std::istringstream malformed(text); calculator::parse_env(malformed); },
                "malformed or ambiguous .env fails");
    }
    const std::pair<const char*, const char*> invalid[] = {
        {"INPUT_MODE", "invalid"}, {"OPTITRACK_SERVER_IP", "256.1.1.1"},
        {"OPTITRACK_LOCAL_IP", "1.2.3"}, {"OPTITRACK_LOCAL_IP", "1.2.3.4.extra"},
        {"OPTITRACK_CONNECTION_TYPE", "udp"}, {"OPTITRACK_COMMAND_PORT", "65536"},
        {"OPTITRACK_DATA_PORT", "0"}, {"OPTITRACK_DATA_PORT", "1511oops"},
        {"INPUT_TIMEOUT_MS", "0"}, {"INPUT_TIMEOUT_MS", "-1"}, {"INPUT_TIMEOUT_MS", "600001"},
        {"REPLAY_SPEED", "0"}, {"REPLAY_SPEED", "nan"}, {"REPLAY_SPEED", "inf"},
        {"REPLAY_FILE", ""}, {"TOOL_TRACKING_ID", ""}, {"TOOL_TRACKING_ID", "2147483648"},
        {"TARGET_TRACKING_ID", "17"}, {"TOOL_AXIS_LOCAL", "0,0,0"},
        {"TOOL_AXIS_LOCAL", "0,0"}, {"TOOL_AXIS_LOCAL", "0,0,1,2"},
        {"REFERENCE_DIRECTION_TARGET_LOCAL", "0,,1"}, {"ANGULAR_TOLERANCE_DEG", "181"},
        {"ANGULAR_TOLERANCE_DEG", "-1"}, {"CONFIGURATION_REVISION", "-1"},
    };
    for (const auto& [key, value] : invalid) {
        auto malformed = values;
        malformed[key] = value;
        rejects([&] { calculator::settings_from_values(malformed, "/mock/config"); },
                std::string("invalid setting rejected: ") + key);
    }
    check(!calculator::settings_from_values({}, "/mock").angular_configuration,
          "no configuration does not invent roles, axes or thresholds");
    calculator::EnvironmentValues multicast{{"OPTITRACK_CONNECTION_TYPE", "multicast"},
        {"OPTITRACK_MULTICAST_IP", "127.0.0.1"}};
    rejects([&] { calculator::settings_from_values(multicast, "/mock"); },
            "multicast mode requires a multicast group");
}

void csv_cases() {
    const calculator::TrackingFrame frame{266, 1.2345678901234567, {
        {17, {0.0416, 1.1044, -0.45}, {-0.005, 0.125, -0.25, 2.0}, 0.00012345678901234567, false},
        {42, {-0.012345678901234567, 0.0, 0.0}, {0, 0, 0, 1}, 0.0, true},
    }};
    std::stringstream recording;
    calculator::write_tracking_csv_header(recording);
    calculator::write_tracking_csv_frame(recording, frame);
    calculator::write_tracking_csv_frame(recording, {267, 1.25, {}});
    calculator::write_tracking_csv_frame(recording, {268, 1.5, {frame.rigid_bodies[1]}});
    calculator::TrackingCsvReader reader(recording);
    calculator::TrackingFrame restored;
    check(reader.next(restored) && restored.frame_number == frame.frame_number &&
          restored.timestamp_seconds == frame.timestamp_seconds && restored.rigid_bodies.size() == 2,
          "recording groups bodies into full frames and retains frame time");
    if (restored.rigid_bodies.size() == 2) {
        const auto& body = restored.rigid_bodies[0];
        check(body.tracking_id == 17 && !body.tracking_valid &&
              body.position_m.z == frame.rigid_bodies[0].position_m.z &&
              body.orientation.x == -0.005 && body.orientation.y == 0.125 &&
              body.orientation.z == -0.25 && body.orientation.w == 2.0 &&
              body.mean_error_m == frame.rigid_bodies[0].mean_error_m &&
              restored.rigid_bodies[1].position_m.x == frame.rigid_bodies[1].position_m.x,
              "CSV round-trip preserves raw XYZW, validity, position and mean error without precision loss");
    }
    check(reader.next(restored) && restored.frame_number == 267 && restored.rigid_bodies.empty(),
          "recordings retain frames with no tracked bodies");
    check(reader.next(restored) && restored.frame_number == 268 && restored.rigid_bodies.size() == 1,
          "reading resumes after an empty frame");
    check(!reader.next(restored), "replay ends at EOF");

    const std::string header = "frame,time,id,x,y,z,qx,qy,qz,qw,mean_error,valid\r\n";
    const std::string row = "0,0,17,+0.0416,1.1044,-0.45,-0.005,0,0,1,2e-4,1\r\n";
    std::istringstream crlf(header + row);
    calculator::TrackingCsvReader crlf_reader(crlf);
    check(crlf_reader.next(restored) && restored.rigid_bodies[0].position_m.x == 0.0416,
          "CSV accepts signed scientific values and CRLF");

    const std::string invalid[] = {
        "incorrect header\n" + row,
        header + "0,0,17,0,0,0,0,0,0,1,0,1,extra\n",
        header + "0,0,17,0,0,0,0,0,0,1,0\n",
        header + "0,0,17,0,0,0,0,0,0,1,0,2\n",
        header + "0,0,17,0,0,0,0,0,0,1,0,1oops\n",
        header + "0,nan,17,0,0,0,0,0,0,1,0,1\n",
        header + "0,0,17,inf,0,0,0,0,0,1,0,1\n",
        header + "0,0,17,0,0,0,0,0,0,1,-1,1\n",
        header + "2147483648,0,17,0,0,0,0,0,0,1,0,1\n",
        header + row + row,
        header + row + "0,1,42,0,0,0,0,0,0,1,0,1\n",
        header + "2,2,17,0,0,0,0,0,0,1,0,1\n" + row,
        header + "0,2,17,0,0,0,0,0,0,1,0,1\n1,1,17,0,0,0,0,0,0,1,0,1\n",
        header + "0,0,,,,,,,,,,\n" + row,
        header + "0,0,,1,,,,,,,,\n",
    };
    for (const auto& text : invalid) {
        rejects([&] {
            std::istringstream malformed(text);
            calculator::TrackingCsvReader bad_reader(malformed);
            while (bad_reader.next(restored)) {}
        }, "corrupt or inconsistent CSV fails");
    }
    std::ostringstream failed;
    failed.setstate(std::ios::badbit);
    rejects([&] { calculator::write_tracking_csv_frame(failed, frame); },
            "recording write errors are reported");
}

}

int main() {
    settings_cases();
    csv_cases();
    return failures == 0 ? 0 : 1;
}
