#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace calculator {

struct DiagnosticPose {
    std::uint32_t frame_number{};
    std::string body_label;
    std::uint32_t tracking_id{};
    std::array<double, 3> position_m{};
    std::array<double, 4> quaternion_xyzw{};
    std::optional<std::array<double, 3>> display_euler_rpy_degrees;
};

struct ParseResult {
    std::optional<DiagnosticPose> pose;
    std::string error;
};

ParseResult parse_diagnostic_line(std::string_view line);

}
