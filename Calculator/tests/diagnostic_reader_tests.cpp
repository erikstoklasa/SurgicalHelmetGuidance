#include "calculator/diagnostic_reader.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string_view description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        ++failures;
    }
}

std::string replace(std::string text, std::string_view from, std::string_view to) {
    const auto position = text.find(from);
    if (position == std::string::npos) {
        std::cerr << "Invalid test fixture: missing " << from << '\n';
        ++failures;
        return {};
    }
    text.replace(position, from.size(), to);
    return text;
}

}

int main() {
    const std::string sample =
        "[Frame #00266] Pen ID=1 | Pos (m): X=+0.0416, Y=+1.1044, Z=-0.4500 "
        "| Quat: qx=-0.005, qy=+0.000, qz=-0.005, qw=+1.000 "
        "| Euler: R=  -0.6\xC2\xB0, P=  -0.0\xC2\xB0, Y=  -0.6\xC2\xB0";
    const auto parsed = calculator::parse_diagnostic_line(sample);
    check(parsed.pose.has_value(), "user's complete sample parses");
    if (parsed.pose) {
        const auto& pose = *parsed.pose;
        check(pose.frame_number == 266, "leading-zero frame is decimal");
        check(pose.body_label == "Pen" && pose.tracking_id == 1, "label and ID preserved");
        check(pose.position_m[0] == 0.0416 && pose.position_m[1] == 1.1044 &&
                  pose.position_m[2] == -0.45, "positions parsed in XYZ order");
        check(pose.quaternion_xyzw[0] == -0.005 && pose.quaternion_xyzw[1] == 0.0 &&
                  pose.quaternion_xyzw[2] == -0.005 && pose.quaternion_xyzw[3] == 1.0,
              "rounded quaternion is retained without normalization");
        check(pose.display_euler_rpy_degrees.has_value(), "optional Euler section retained");
        if (pose.display_euler_rpy_degrees) {
            check((*pose.display_euler_rpy_degrees)[0] == -0.6 &&
                      (*pose.display_euler_rpy_degrees)[2] == -0.6,
                  "Euler values use RPY order");
            check(std::signbit((*pose.display_euler_rpy_degrees)[1]),
                  "signed display zero survives parsing");
        }
    }

    const auto without_euler = sample.substr(0, sample.find(" | Euler:"));
    const auto minimal = calculator::parse_diagnostic_line(without_euler);
    check(minimal.pose && !minimal.pose->display_euler_rpy_degrees,
          "pose does not require the redundant Euler display");
    check(calculator::parse_diagnostic_line(" \t" + sample + "\r").pose.has_value(),
          "surrounding whitespace and CRLF accepted");
    const auto scientific = calculator::parse_diagnostic_line(
        replace(without_euler, "+0.0416", "-4.16e-2"));
    check(scientific.pose && scientific.pose->position_m[0] == -0.0416,
          "signed scientific notation accepted");
    check(calculator::parse_diagnostic_line(
              replace(without_euler, "Pen ID=", "My Pen ID=")).pose.has_value(),
          "body labels may contain spaces");
    check(calculator::parse_diagnostic_line(
              replace(sample, "-0.6\xC2\xB0", "-0.6deg")).pose.has_value(),
          "ASCII degree suffix accepted");

    const std::vector<std::string> invalid = {
        "",
        sample + " unexpected",
        sample + "\n" + sample,
        replace(sample, "00266", "4294967296"),
        replace(sample, "ID=1", "ID=4294967296"),
        replace(sample, "ID=1", "ID=-1"),
        replace(sample, "+0.0416", "1e309"),
        replace(sample, "+0.0416", "nan"),
        replace(sample, "+0.0416", "inf"),
        replace(sample, "Y=+1.1044,", ""),
        replace(sample, "qw=+1.000", "qw=1e309"),
        replace(replace(replace(without_euler, "qx=-0.005", "qx=0"),
                        "qz=-0.005", "qz=0"), "qw=+1.000", "qw=0"),
        replace(sample, "Y=  -0.6\xC2\xB0", "Y=")
    };
    for (std::size_t i = 0; i < invalid.size(); ++i) {
        const auto result = calculator::parse_diagnostic_line(invalid[i]);
        check(!result.pose && !result.error.empty(),
              "malformed record rejected with an explanation: " + std::to_string(i));
    }
    return failures == 0 ? 0 : 1;
}
