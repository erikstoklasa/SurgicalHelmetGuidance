#include "calculator/input_settings.hpp"
#include "calculator/natnet_source.hpp"
#include "calculator/tracking_csv.hpp"

#include <charconv>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

volatile std::sig_atomic_t stopped = 0;

void stop(int) { stopped = 1; }

struct Options {
    std::filesystem::path env_file;
    std::optional<calculator::InputMode> mode;
    std::optional<std::size_t> max_frames;
    std::filesystem::path record_path;
    bool fast = false;
    bool help = false;
};

bool done(std::size_t count, const Options& options) {
    return stopped || (options.max_frames && count >= *options.max_frames);
}

const char* status_name(calculator::AngularStatus status) {
    using enum calculator::AngularStatus;
    switch (status) {
        case NotEvaluated: return "NotEvaluated";
        case Ok: return "Ok";
        case InvalidConfiguration: return "InvalidConfiguration";
        case InvalidFrame: return "InvalidFrame";
        case MissingTool: return "MissingTool";
        case MissingTarget: return "MissingTarget";
        case DuplicateTrackingId: return "DuplicateTrackingId";
        case ToolNotTracked: return "ToolNotTracked";
        case TargetNotTracked: return "TargetNotTracked";
        case InvalidToolOrientation: return "InvalidToolOrientation";
        case InvalidTargetOrientation: return "InvalidTargetOrientation";
    }
    return "NotEvaluated";
}

calculator::AngularResult evaluate_frame(
    const calculator::TrackingFrame& frame,
    const calculator::AngularConfiguration& configuration) {
    std::vector<calculator::RigidBodyOrientation> orientations;
    orientations.reserve(frame.rigid_bodies.size());
    for (const auto& body : frame.rigid_bodies) {
        orientations.push_back({body.tracking_id, body.orientation, body.tracking_valid});
    }
    return calculator::evaluate_angular_alignment(
        {frame.frame_number, frame.timestamp_seconds, orientations}, configuration);
}

void print_frame(const calculator::TrackingFrame& frame, const char* source,
                 const std::optional<calculator::AngularConfiguration>& configuration) {
    std::cout << "{\"source\":\"" << source << "\",\"frame_number\":" << frame.frame_number
              << ",\"timestamp_seconds\":" << frame.timestamp_seconds << ",\"rigid_bodies\":[";
    bool first = true;
    for (const auto& body : frame.rigid_bodies) {
        if (!first) {
            std::cout << ',';
        }
        first = false;
        std::cout << "{\"tracking_id\":" << body.tracking_id
                  << ",\"position_m\":[" << body.position_m.x << ',' << body.position_m.y << ',' << body.position_m.z
                  << "],\"quaternion_xyzw\":[" << body.orientation.x << ',' << body.orientation.y << ','
                  << body.orientation.z << ',' << body.orientation.w
                  << "],\"mean_error_m\":" << body.mean_error_m
                  << ",\"tracking_valid\":" << (body.tracking_valid ? "true" : "false") << '}';
    }
    std::cout << "],\"angular_result\":";
    if (!configuration) {
        std::cout << "null";
    } else {
        const auto result = evaluate_frame(frame, *configuration);
        std::cout << "{\"status\":\"" << status_name(result.status)
                  << "\",\"configuration_revision\":" << result.configuration_revision
                  << ",\"measurement\":";
        if (result.measurement) {
            std::cout << "{\"error_radians\":" << result.measurement->error_radians
                      << ",\"aligned\":" << (result.measurement->aligned ? "true" : "false") << '}';
        } else {
            std::cout << "null";
        }
        std::cout << '}';
    }
    std::cout << "}\n";
    std::cout.flush();
    if (!std::cout) {
        throw std::runtime_error("output write failed");
    }
}

std::filesystem::path default_env() {
    if (std::filesystem::exists(".env")) {
        return ".env";
    }
    if (std::filesystem::exists("Calculator/.env")) {
        return "Calculator/.env";
    }
    return ".env";
}

Options parse_options(int argc, char** argv) {
    Options options;
    options.env_file = default_env();
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--help" || argument == "-h") {
            options.help = true;
            return options;
        }
        if (argument == "--fast") {
            options.fast = true;
            continue;
        }
        if (i + 1 == argc) {
            throw std::runtime_error("missing value for " + std::string(argument));
        }
        const std::string value = argv[++i];
        if (argument == "--env") {
            options.env_file = value;
        } else if (argument == "--source") {
            options.mode = calculator::parse_input_mode(value);
        } else if (argument == "--record") {
            options.record_path = value;
        } else if (argument == "--max-frames") {
            std::size_t count = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), count);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || count == 0) {
                throw std::runtime_error("--max-frames must be a positive integer");
            }
            options.max_frames = count;
        } else {
            throw std::runtime_error("unknown argument: " + std::string(argument));
        }
    }
    return options;
}

std::string read_live(const calculator::InputSettings& settings, const Options& options,
                      std::size_t& count) {
    calculator::NatNetSource live;
    try {
        std::cerr << "Trying live OptiTrack input.\n";
        live.connect(settings.network);
    } catch (const std::exception& error) {
        return error.what();
    }

    std::ofstream recording;
    while (!done(count, options)) {
        std::optional<calculator::TrackingFrame> frame;
        try {
            frame = live.wait_next(settings.frame_timeout);
        } catch (const std::exception& error) {
            return error.what();
        }
        if (done(count, options)) {
            break;
        }
        if (!frame) {
            return "no fresh OptiTrack frames within INPUT_TIMEOUT_MS";
        }
        if (!options.record_path.empty() && !recording.is_open()) {
            if (!options.record_path.parent_path().empty()) {
                std::filesystem::create_directories(options.record_path.parent_path());
            }
            recording.open(options.record_path);
            if (!recording) {
                throw std::runtime_error("unable to create live recording");
            }
            calculator::write_tracking_csv_header(recording);
            std::cerr << "Recording live input to " << options.record_path << '\n';
        }
        if (recording.is_open()) {
            calculator::write_tracking_csv_frame(recording, *frame);
        }
        print_frame(*frame, "live", settings.angular_configuration);
        ++count;
    }
    return {};
}

void read_replay(const calculator::InputSettings& settings, const Options& options,
                  std::size_t& count) {
    calculator::TrackingCsvReader replay(settings.replay_file);
    calculator::TrackingFrame frame;
    std::optional<double> first_timestamp;
    std::size_t replay_count = 0;
    const auto started = std::chrono::steady_clock::now();
    while (!done(count, options) && replay.next(frame)) {
        if (!first_timestamp) {
            first_timestamp = frame.timestamp_seconds;
        }
        if (!options.fast) {
            const auto seconds = std::chrono::duration<double>(
                (frame.timestamp_seconds - *first_timestamp) / settings.replay_speed);
            const auto remaining = std::chrono::steady_clock::time_point::max() - started;
            if (seconds.count() > std::chrono::duration<double>(remaining).count()) {
                throw std::runtime_error("replay timestamp exceeds the supported clock range");
            }
            const auto due = started +
                std::chrono::duration_cast<std::chrono::steady_clock::duration>(seconds);
            while (!stopped && std::chrono::steady_clock::now() < due) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        if (done(count, options)) {
            break;
        }
        print_frame(frame, "replay", settings.angular_configuration);
        ++count;
        ++replay_count;
    }
    if (replay_count == 0 && !stopped) {
        throw std::runtime_error("replay contains no tracking frames");
    }
    std::cerr << "Processed " << count << " tracking frames.\n";
}

}

int main(int argc, char** argv) {
    try {
        const auto options = parse_options(argc, argv);
        if (options.help) {
            std::cout << "Usage: calculator_host [--env PATH] [--source auto|live|replay]\n"
                         "                       [--max-frames N] [--fast] [--record PATH]\n"
                         "--fast replays without delays; --record saves consumed live frames as CSV.\n";
            return 0;
        }
        auto settings = calculator::load_input_settings(options.env_file);
        if (options.mode) {
            settings.mode = *options.mode;
        }
        if (settings.mode == calculator::InputMode::Replay && !options.record_path.empty()) {
            throw std::runtime_error("--record requires live or auto input; replay never writes a live recording");
        }
        if (!options.record_path.empty() && std::filesystem::exists(options.record_path)) {
            throw std::runtime_error("recording already exists; choose a new output path");
        }
        std::signal(SIGINT, stop);
        std::signal(SIGTERM, stop);
        std::cout.imbue(std::locale::classic());
        std::cout << std::setprecision(std::numeric_limits<double>::max_digits10);
        if (!settings.angular_configuration) {
            std::cerr << "Angular calculation is unconfigured; output will contain tracking frames only.\n";
        }
        std::size_t count = 0;
        if (settings.mode != calculator::InputMode::Replay) {
            const auto live_failure = read_live(settings, options, count);
            if (done(count, options)) {
                return 0;
            }
            if (settings.mode == calculator::InputMode::Live) {
                throw std::runtime_error(live_failure);
            }
            std::cerr << "Live input unavailable: " << live_failure << "\nSwitching to replay: "
                      << settings.replay_file << '\n';
            if (!options.record_path.empty()) {
                std::cerr << "Replay frames will not be written to the live recording.\n";
            }
        } else {
            std::cerr << "Replaying " << settings.replay_file << '\n';
        }
        read_replay(settings, options, count);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "calculator_host: " << error.what() << '\n';
        return 1;
    }
}
