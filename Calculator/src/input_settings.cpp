#include "calculator/input_settings.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <string_view>

namespace calculator {
namespace {

constexpr std::array keys{
    "INPUT_MODE", "OPTITRACK_SERVER_IP", "OPTITRACK_LOCAL_IP",
    "OPTITRACK_CONNECTION_TYPE", "OPTITRACK_COMMAND_PORT", "OPTITRACK_DATA_PORT",
    "OPTITRACK_MULTICAST_IP", "INPUT_TIMEOUT_MS", "REPLAY_FILE", "REPLAY_SPEED",
    "TOOL_TRACKING_ID", "TARGET_TRACKING_ID", "TOOL_AXIS_LOCAL",
    "REFERENCE_DIRECTION_TARGET_LOCAL", "ANGULAR_TOLERANCE_DEG", "CONFIGURATION_REVISION",
};

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) {
        return {};
    }
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

std::string get(const EnvironmentValues& values, const char* key,
                std::string fallback = {}) {
    const auto found = values.find(key);
    return found == values.end() ? fallback : found->second;
}

template <typename T>
T number(std::string_view text, const char* key) {
    text = trim(text);
    if (!text.empty() && text.front() == '+') {
        text.remove_prefix(1);
    }
    if (text.empty()) {
        throw std::runtime_error(std::string("missing number for ") + key);
    }
    T value{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
        !std::isfinite(static_cast<double>(value))) {
        throw std::runtime_error(std::string("invalid number for ") + key);
    }
    return value;
}

bool ipv4(std::string_view address) {
    for (int i = 0; i < 4; ++i) {
        const auto end = address.find('.');
        const auto part = address.substr(0, end);
        unsigned value = 0;
        const auto parsed = std::from_chars(part.data(), part.data() + part.size(), value);
        if (part.empty() || part.size() > 3 || parsed.ec != std::errc{} ||
            parsed.ptr != part.data() + part.size() || value > 255 ||
            (i < 3 && end == std::string_view::npos) ||
            (i == 3 && end != std::string_view::npos)) {
            return false;
        }
        if (i < 3) {
            address.remove_prefix(end + 1);
        }
    }
    return true;
}

Vec3 direction(const std::string& text, const char* key) {
    std::string_view remaining = text;
    double values[3]{};
    for (int i = 0; i < 3; ++i) {
        const auto comma = remaining.find(',');
        if ((i < 2 && comma == std::string_view::npos) ||
            (i == 2 && comma != std::string_view::npos)) {
            throw std::runtime_error(std::string(key) + " requires three comma-separated values");
        }
        values[i] = number<double>(remaining.substr(0, comma), key);
        if (i < 2) {
            remaining.remove_prefix(comma + 1);
        }
    }
    return {values[0], values[1], values[2]};
}

std::uint16_t read_port(const EnvironmentValues& values, const char* key,
                        std::uint16_t default_port) {
    const auto port = number<unsigned>(get(values, key, std::to_string(default_port)), key);
    if (port == 0 || port > 65535) {
        throw std::runtime_error(std::string(key) + " must be in [1, 65535]");
    }
    return static_cast<std::uint16_t>(port);
}

NetworkSettings read_network_settings(const EnvironmentValues& values) {
    NetworkSettings network;
    network.server_ip = get(values, "OPTITRACK_SERVER_IP");
    network.local_ip = get(values, "OPTITRACK_LOCAL_IP");
    network.multicast_ip = get(values, "OPTITRACK_MULTICAST_IP", network.multicast_ip);
    for (const auto* key : {"OPTITRACK_SERVER_IP", "OPTITRACK_LOCAL_IP", "OPTITRACK_MULTICAST_IP"}) {
        const auto address = get(values, key);
        if (!address.empty() && !ipv4(address)) {
            throw std::runtime_error(std::string(key) + " must be an IPv4 address");
        }
    }
    const auto connection = get(values, "OPTITRACK_CONNECTION_TYPE", "unicast");
    if (connection != "unicast" && connection != "multicast") {
        throw std::runtime_error("OPTITRACK_CONNECTION_TYPE must be unicast or multicast");
    }
    network.multicast = connection == "multicast";
    if (network.multicast) {
        if (network.multicast_ip.empty()) {
            throw std::runtime_error("OPTITRACK_MULTICAST_IP is required for multicast");
        }
        const auto first_octet = number<unsigned>(std::string_view(network.multicast_ip).substr(
            0, network.multicast_ip.find('.')), "OPTITRACK_MULTICAST_IP");
        if (first_octet < 224 || first_octet > 239) {
            throw std::runtime_error("OPTITRACK_MULTICAST_IP must be a multicast IPv4 address");
        }
    }
    network.command_port = read_port(values, "OPTITRACK_COMMAND_PORT", network.command_port);
    network.data_port = read_port(values, "OPTITRACK_DATA_PORT", network.data_port);
    return network;
}

std::optional<AngularConfiguration> read_angular_configuration(const EnvironmentValues& values) {
    constexpr std::array angular_keys{
        "TOOL_TRACKING_ID", "TARGET_TRACKING_ID", "TOOL_AXIS_LOCAL",
        "REFERENCE_DIRECTION_TARGET_LOCAL", "ANGULAR_TOLERANCE_DEG",
    };
    const auto supplied = std::count_if(angular_keys.begin(), angular_keys.end(),
        [&](const char* key) { return !get(values, key).empty(); });
    if (supplied == 0) {
        return std::nullopt;
    }
    if (static_cast<std::size_t>(supplied) != angular_keys.size()) {
        throw std::runtime_error(
            "angular calculation requires both IDs, both local directions and ANGULAR_TOLERANCE_DEG");
    }

    AngularConfiguration configuration;
    configuration.revision = number<std::uint64_t>(
        get(values, "CONFIGURATION_REVISION", "1"), "CONFIGURATION_REVISION");
    configuration.tool_tracking_id = number<TrackingId>(get(values, "TOOL_TRACKING_ID"), "TOOL_TRACKING_ID");
    configuration.target_tracking_id = number<TrackingId>(get(values, "TARGET_TRACKING_ID"), "TARGET_TRACKING_ID");
    configuration.tool_axis_local = direction(get(values, "TOOL_AXIS_LOCAL"), "TOOL_AXIS_LOCAL");
    configuration.reference_direction_target_local = direction(
        get(values, "REFERENCE_DIRECTION_TARGET_LOCAL"), "REFERENCE_DIRECTION_TARGET_LOCAL");
    configuration.tolerance_radians = number<double>(
        get(values, "ANGULAR_TOLERANCE_DEG"), "ANGULAR_TOLERANCE_DEG") * std::numbers::pi_v<double> / 180.0;
    if (evaluate_angular_alignment({}, configuration).status == AngularStatus::InvalidConfiguration) {
        throw std::runtime_error(
            "invalid angular configuration: IDs must differ, directions must be nonzero "
            "and tolerance must be in [0, 180] degrees");
    }
    return configuration;
}

}

EnvironmentValues parse_env(std::istream& input) {
    EnvironmentValues values;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        auto text = trim(line);
        if (text.empty() || text.front() == '#') {
            continue;
        }
        if (text.starts_with("export ")) {
            text = trim(text.substr(7));
        }
        const auto equal = text.find('=');
        const std::string key(trim(text.substr(0, equal)));
        const bool known = std::find(keys.begin(), keys.end(), key) != keys.end();
        if (equal == std::string_view::npos || !known || values.contains(key)) {
            throw std::runtime_error("invalid, unknown or duplicate setting at .env line " +
                                     std::to_string(line_number));
        }
        auto value = trim(text.substr(equal + 1));
        if (!value.empty() && (value.front() == '\'' || value.front() == '"')) {
            const auto closing = value.find(value.front(), 1);
            if (closing == std::string_view::npos) {
                throw std::runtime_error("invalid quoted setting at .env line " +
                                         std::to_string(line_number));
            }
            const auto trailing = trim(value.substr(closing + 1));
            if (!trailing.empty() && trailing.front() != '#') {
                throw std::runtime_error("invalid quoted setting at .env line " +
                                         std::to_string(line_number));
            }
            value = value.substr(1, closing - 1);
        } else {
            const auto comment = value.find('#');
            value = trim(value.substr(0, comment));
        }
        values.emplace(key, value);
    }
    if (input.bad() || (input.fail() && !input.eof())) {
        throw std::runtime_error("unable to read .env file");
    }
    return values;
}

InputMode parse_input_mode(const std::string& value) {
    if (value == "auto") {
        return InputMode::Auto;
    }
    if (value == "live") {
        return InputMode::Live;
    }
    if (value == "replay") {
        return InputMode::Replay;
    }
    throw std::runtime_error("INPUT_MODE must be auto, live or replay");
}

InputSettings settings_from_values(const EnvironmentValues& values,
                                   const std::filesystem::path& directory) {
    InputSettings settings;
    settings.mode = parse_input_mode(get(values, "INPUT_MODE", "auto"));
    settings.network = read_network_settings(values);
    const auto timeout = number<unsigned>(get(values, "INPUT_TIMEOUT_MS", "2000"), "INPUT_TIMEOUT_MS");
    if (timeout == 0 || timeout > 600000) {
        throw std::runtime_error("INPUT_TIMEOUT_MS must be in [1, 600000]");
    }
    settings.frame_timeout = std::chrono::milliseconds(timeout);
    settings.replay_speed = number<double>(get(values, "REPLAY_SPEED", "1"), "REPLAY_SPEED");
    if (settings.replay_speed <= 0.0) {
        throw std::runtime_error("REPLAY_SPEED must be positive");
    }
    settings.replay_file = get(values, "REPLAY_FILE", "examples/mock_tracking.csv");
    if (settings.replay_file.empty()) {
        throw std::runtime_error("REPLAY_FILE must not be empty");
    }
    if (settings.replay_file.is_relative()) {
        settings.replay_file = (directory / settings.replay_file).lexically_normal();
    }

    settings.angular_configuration = read_angular_configuration(values);
    return settings;
}

InputSettings load_input_settings(const std::filesystem::path& env_file) {
    std::ifstream file(env_file);
    if (!file) {
        throw std::runtime_error("unable to open " + env_file.string() +
                                 "; copy Calculator/.env.example to Calculator/.env first");
    }
    auto values = parse_env(file);
    for (const auto* key : keys) {
        if (const char* value = std::getenv(key)) {
            values[key] = value;
        }
    }
    return settings_from_values(values, std::filesystem::absolute(env_file).parent_path());
}

}
