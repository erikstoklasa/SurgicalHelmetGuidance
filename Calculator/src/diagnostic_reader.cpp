#include "calculator/diagnostic_reader.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <regex>
#include <system_error>
#include <utility>

namespace calculator {
namespace {

const std::regex& record_pattern() {
    static const std::string number =
        R"(([+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?))";
    static const std::string degree = "(?:\xC2\xB0|deg)";
    static const std::regex pattern(
        R"(^\s*\[Frame\s+#([0-9]+)\]\s+([^|\r\n]+?)\s+ID\s*=\s*([0-9]+)\s*\|\s*Pos\s*\(m\)\s*:\s*X\s*=\s*)" +
        number + R"(\s*,\s*Y\s*=\s*)" + number +
        R"(\s*,\s*Z\s*=\s*)" + number +
        R"(\s*\|\s*Quat\s*:\s*qx\s*=\s*)" + number +
        R"(\s*,\s*qy\s*=\s*)" + number +
        R"(\s*,\s*qz\s*=\s*)" + number +
        R"(\s*,\s*qw\s*=\s*)" + number +
        R"((?:\s*\|\s*Euler\s*:\s*R\s*=\s*)" + number +
        R"(\s*)" + degree +
        R"(\s*,\s*P\s*=\s*)" + number + R"(\s*)" + degree +
        R"(\s*,\s*Y\s*=\s*)" + number + R"(\s*)" + degree +
        R"()?\s*$)");
    return pattern;
}

bool read_id(const std::ssub_match& match, std::uint32_t& value) {
    const std::string token = match.str();
    const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
    return result.ec == std::errc{} && result.ptr == token.data() + token.size();
}

bool read_number(const std::ssub_match& match, double& value) {
    const std::string token = match.str();
    const char* begin = token.data();
    const char* end = begin + token.size();
    // from_chars rejects a leading '+'.
    if (begin != end && *begin == '+') {
        ++begin;
    }
    const auto result = std::from_chars(begin, end, value);
    return result.ec == std::errc{} && result.ptr == end && std::isfinite(value);
}

ParseResult failure(std::string message) {
    return {std::nullopt, std::move(message)};
}

}

ParseResult parse_diagnostic_line(std::string_view line) {
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    if (line.find_first_of("\r\n") != std::string_view::npos) {
        return failure("expected one diagnostic record on one line");
    }

    const std::string text(line);
    std::smatch fields;
    if (!std::regex_match(text, fields, record_pattern())) {
        return failure("expected [Frame #N] LABEL ID=N | Pos (m): X=..., Y=..., Z=... "
                       "| Quat: qx=..., qy=..., qz=..., qw=... "
                       "with an optional complete Euler section");
    }

    DiagnosticPose pose;
    if (!read_id(fields[1], pose.frame_number)) {
        return failure("frame number is outside the uint32 range");
    }
    if (!read_id(fields[3], pose.tracking_id)) {
        return failure("tracking ID is outside the uint32 range");
    }
    pose.body_label = fields[2].str();
    const auto first = pose.body_label.find_first_not_of(" \t");
    const auto last = pose.body_label.find_last_not_of(" \t");
    if (first == std::string::npos) {
        return failure("body label must not be empty");
    }
    pose.body_label = pose.body_label.substr(first, last - first + 1);
    if (std::any_of(pose.body_label.begin(), pose.body_label.end(),
                    [](unsigned char ch) { return std::iscntrl(ch) != 0; })) {
        return failure("body label must not contain control characters");
    }

    for (std::size_t i = 0; i < pose.position_m.size(); ++i) {
        if (!read_number(fields[4 + i], pose.position_m[i])) {
            return failure("position component is outside the finite numeric range");
        }
    }
    for (std::size_t i = 0; i < pose.quaternion_xyzw.size(); ++i) {
        if (!read_number(fields[7 + i], pose.quaternion_xyzw[i])) {
            return failure("quaternion component is outside the finite numeric range");
        }
    }
    if (std::all_of(pose.quaternion_xyzw.begin(), pose.quaternion_xyzw.end(),
                    [](double value) { return value == 0.0; })) {
        return failure("zero quaternion cannot represent an orientation");
    }

    if (fields[11].matched) {
        std::array<double, 3> euler{};
        for (std::size_t i = 0; i < euler.size(); ++i) {
            if (!read_number(fields[11 + i], euler[i])) {
                return failure("Euler display component is outside the finite numeric range");
            }
        }
        pose.display_euler_rpy_degrees = euler;
    }
    return {std::move(pose), {}};
}

}
