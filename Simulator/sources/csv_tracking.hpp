#pragma once

#include "../core/tracking_frame.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

inline std::vector<TrackingFrame> readTrackingCSV(std::istream& input)
{
    std::vector<TrackingFrame> frames;
    std::string line;
    std::getline(input, line); // Header
    size_t lineNumber = 1;

    while (std::getline(input, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;

        auto error = [lineNumber](const std::string& message) {
            return std::runtime_error("CSV line " + std::to_string(lineNumber) + ": " + message);
        };
        if (std::count(line.begin(), line.end(), ',') != 11)
            throw error("expected 12 columns");

        std::istringstream row(line);
        auto read = [&](auto& value) {
            std::string field;
            std::getline(row, field, ',');
            std::string_view text(field);
            while (text.starts_with(' ') || text.starts_with('\t')) text.remove_prefix(1);
            while (text.ends_with(' ') || text.ends_with('\t')) text.remove_suffix(1);
            if (text.starts_with('+')) text.remove_prefix(1);
            const auto end = text.data() + text.size();
            const auto [ptr, ec] = std::from_chars(text.data(), end, value);
            if (ec != std::errc{} || ptr != end || !std::isfinite(value))
                throw error("invalid number '" + field + "'");
        };

        uint32_t number;
        double time;
        read(number);
        read(time);
        if (frames.empty() || number != frames.back().frameNumber) {
            if (!frames.empty() && (number < frames.back().frameNumber || time < frames.back().timestampSeconds))
                throw error("frames must be in time order");
            frames.push_back({number, time, {}});
            // Calculator recordings can have a frame with no bodies.
            if (line.ends_with(",,,,,,,,,,"))
                continue;
        } else if (time != frames.back().timestampSeconds || frames.back().rigidBodies.empty()) {
            throw error("inconsistent rows in the same frame");
        }

        TrackedRigidBody body;
        read(body.id);
        read(body.position.x);
        read(body.position.y);
        read(body.position.z);
        read(body.rotation.x);
        read(body.rotation.y);
        read(body.rotation.z);
        read(body.rotation.w);
        read(body.meanError);
        int valid;
        read(valid);
        if (valid != 0 && valid != 1)
            throw error("valid must be 0 or 1");
        body.trackingValid = valid == 1;
        auto& bodies = frames.back().rigidBodies;
        if (std::any_of(bodies.begin(), bodies.end(), [&](const auto& b) { return b.id == body.id; }))
            throw error("duplicate tracker ID");
        bodies.push_back(body);
    }

    if (input.bad())
        throw std::runtime_error("CSV read failed");
    if (frames.empty())
        throw std::runtime_error("CSV contains no tracking frames");
    return frames;
}

inline std::vector<TrackingFrame> loadTrackingCSV(const std::string& path)
{
    std::ifstream file(path);
    if (!file)
        throw std::runtime_error("cannot open file");
    return readTrackingCSV(file);
}
