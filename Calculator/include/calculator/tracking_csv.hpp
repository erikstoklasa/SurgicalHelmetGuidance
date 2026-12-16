#pragma once

#include "calculator/tracking_frame.hpp"

#include <filesystem>
#include <fstream>
#include <istream>
#include <optional>
#include <ostream>
#include <string>

namespace calculator {

class TrackingCsvReader {
public:
    explicit TrackingCsvReader(const std::filesystem::path& path);
    explicit TrackingCsvReader(std::istream& input);
    TrackingCsvReader(const TrackingCsvReader&) = delete;
    TrackingCsvReader& operator=(const TrackingCsvReader&) = delete;
    bool next(TrackingFrame& frame);

private:
    void read_header();
    std::ifstream file_;
    std::istream* input_;
    std::string pending_line_;
    std::size_t line_number_ = 1;
    std::optional<std::int32_t> last_frame_;
    double last_timestamp_ = 0.0;
};

void write_tracking_csv_header(std::ostream& output);
void write_tracking_csv_frame(std::ostream& output, const TrackingFrame& frame);

}
