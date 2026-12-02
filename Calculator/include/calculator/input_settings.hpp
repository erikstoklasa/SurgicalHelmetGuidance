#pragma once

#include "calculator/angular_alignment.hpp"

#include <chrono>
#include <filesystem>
#include <istream>
#include <map>
#include <optional>
#include <string>

namespace calculator {

enum class InputMode { Auto, Live, Replay };

struct NetworkSettings {
    std::string server_ip;
    std::string local_ip;
    bool multicast = false;
    std::uint16_t command_port = 1510;
    std::uint16_t data_port = 1511;
    std::string multicast_ip = "239.255.42.99";
};

struct InputSettings {
    InputMode mode = InputMode::Auto;
    NetworkSettings network;
    std::chrono::milliseconds frame_timeout{2000};
    std::filesystem::path replay_file;
    double replay_speed = 1.0;
    std::optional<AngularConfiguration> angular_configuration;
};

using EnvironmentValues = std::map<std::string, std::string>;

EnvironmentValues parse_env(std::istream& input);
InputMode parse_input_mode(const std::string& value);
InputSettings settings_from_values(const EnvironmentValues& values,
                                   const std::filesystem::path& directory);
InputSettings load_input_settings(const std::filesystem::path& env_file);

}
