#include "calculator/tracking_csv.hpp"

#include <array>
#include <charconv>
#include <iomanip>
#include <limits>
#include <locale>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace calculator {
namespace {

constexpr std::string_view header = "frame,time,id,x,y,z,qx,qy,qz,qw,mean_error,valid";

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

template <typename T>
T number(std::string_view text) {
    text = trim(text);
    if (!text.empty() && text.front() == '+') text.remove_prefix(1);
    if (text.empty()) throw std::runtime_error("empty numeric CSV field");
    T result{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
        throw std::runtime_error("invalid numeric CSV field");
    }
    return result;
}

struct Row {
    std::int32_t frame;
    double time;
    std::optional<TrackedRigidBody> body;
};

Row parse_row(std::string_view line) {
    std::array<std::string_view, 12> fields;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto comma = line.find(',');
        if ((i < fields.size() - 1 && comma == std::string_view::npos) ||
            (i == fields.size() - 1 && comma != std::string_view::npos)) {
            throw std::runtime_error("expected 12 CSV fields");
        }
        fields[i] = trim(line.substr(0, comma));
        if (i < fields.size() - 1) line.remove_prefix(comma + 1);
    }
    Row row{number<std::int32_t>(fields[0]), number<double>(fields[1]), std::nullopt};
    if (fields[2].empty()) {
        for (std::size_t i = 3; i < fields.size(); ++i) {
            if (!fields[i].empty()) throw std::runtime_error("empty-frame row contains body fields");
        }
        return row;
    }
    TrackedRigidBody body;
    body.tracking_id = number<TrackingId>(fields[2]);
    body.position_m = {number<double>(fields[3]), number<double>(fields[4]), number<double>(fields[5])};
    body.orientation = {number<double>(fields[6]), number<double>(fields[7]),
                        number<double>(fields[8]), number<double>(fields[9])};
    body.mean_error_m = number<double>(fields[10]);
    if (fields[11] != "0" && fields[11] != "1") {
        throw std::runtime_error("CSV tracking validity must be 0 or 1");
    }
    body.tracking_valid = fields[11] == "1";
    row.body = body;
    return row;
}

}

TrackingCsvReader::TrackingCsvReader(const std::filesystem::path& path)
    : file_(path), input_(&file_) {
    if (!file_) throw std::runtime_error("unable to open replay file: " + path.string());
    read_header();
}

TrackingCsvReader::TrackingCsvReader(std::istream& input) : input_(&input) {
    read_header();
}

void TrackingCsvReader::read_header() {
    std::string line;
    if (!std::getline(*input_, line) || trim(line) != header) {
        throw std::runtime_error("expected CSV header: " + std::string(header));
    }
}

bool TrackingCsvReader::next(TrackingFrame& frame) {
    std::optional<TrackingFrame> next_frame;
    bool empty_frame = false;
    std::string line;
    try {
        while (true) {
            if (!pending_line_.empty()) {
                line = std::move(pending_line_);
                pending_line_.clear();
            } else {
                if (!std::getline(*input_, line)) break;
                ++line_number_;
            }
            if (trim(line).empty()) continue;
            const auto row = parse_row(line);
            if (next_frame && row.frame != next_frame->frame_number) {
                pending_line_ = std::move(line);
                break;
            }
            if (!next_frame) {
                if (last_frame_ && (row.frame <= *last_frame_ || row.time < last_timestamp_)) {
                    throw std::runtime_error("CSV frame numbers must increase and timestamps must not decrease");
                }
                next_frame = TrackingFrame{row.frame, row.time, {}};
            } else if (row.time != next_frame->timestamp_seconds || empty_frame || !row.body) {
                throw std::runtime_error("inconsistent rows within a CSV frame");
            }
            empty_frame = !row.body;
            if (row.body) next_frame->rigid_bodies.push_back(*row.body);
        }
        if (input_->bad() || (input_->fail() && !input_->eof())) {
            throw std::runtime_error("replay file read failed");
        }
        if (!next_frame) return false;
        validate_tracking_frame(*next_frame);
    } catch (const std::exception& error) {
        throw std::runtime_error("CSV line " + std::to_string(line_number_) + ": " + error.what());
    }
    last_frame_ = next_frame->frame_number;
    last_timestamp_ = next_frame->timestamp_seconds;
    frame = std::move(*next_frame);
    return true;
}

void write_tracking_csv_header(std::ostream& output) {
    output.imbue(std::locale::classic());
    output << header << '\n';
    if (!output) throw std::runtime_error("recording header write failed");
}

void write_tracking_csv_frame(std::ostream& output, const TrackingFrame& frame) {
    validate_tracking_frame(frame);
    output << std::setprecision(std::numeric_limits<double>::max_digits10);
    if (frame.rigid_bodies.empty()) {
        output << frame.frame_number << ',' << frame.timestamp_seconds << ",,,,,,,,,,\n";
    }
    for (const auto& body : frame.rigid_bodies) {
        output << frame.frame_number << ',' << frame.timestamp_seconds << ',' << body.tracking_id
               << ',' << body.position_m.x << ',' << body.position_m.y << ',' << body.position_m.z
               << ',' << body.orientation.x << ',' << body.orientation.y
               << ',' << body.orientation.z << ',' << body.orientation.w
               << ',' << body.mean_error_m << ',' << (body.tracking_valid ? 1 : 0) << '\n';
    }
    output.flush();
    if (!output) throw std::runtime_error("recording frame write failed");
}

}
