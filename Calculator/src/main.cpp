#include "calculator/diagnostic_reader.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <string>

namespace {

void print_pose(const calculator::DiagnosticPose& pose) {
    std::cout << "{\"frame_number\":" << pose.frame_number
              << ",\"body_label\":" << std::quoted(pose.body_label)
              << ",\"tracking_id\":" << pose.tracking_id
              << ",\"position_m\":[" << pose.position_m[0] << ','
              << pose.position_m[1] << ',' << pose.position_m[2]
              << "],\"quaternion_xyzw\":[" << pose.quaternion_xyzw[0] << ','
              << pose.quaternion_xyzw[1] << ',' << pose.quaternion_xyzw[2] << ','
              << pose.quaternion_xyzw[3] << ']';
    if (pose.display_euler_rpy_degrees) {
        const auto& euler = *pose.display_euler_rpy_degrees;
        std::cout << ",\"display_euler_rpy_degrees\":["
                  << euler[0] << ',' << euler[1] << ',' << euler[2] << ']';
    }
    std::cout << "}\n";
}

}

int main(int argc, char** argv) {
    if (argc > 2) {
        std::cerr << "Usage: calculator_reader [FILE|-]\n";
        return 2;
    }
    if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
        std::cout << "Usage: calculator_reader [FILE|-]\n"
                     "Read one OptiTrack diagnostic pose per nonblank line.\n"
                     "Without FILE, or with -, read standard input. Output is JSON Lines.\n";
        return 0;
    }

    std::ifstream file;
    std::istream* input = &std::cin;
    std::string source = "<stdin>";
    if (argc == 2 && std::string(argv[1]) != "-") {
        source = argv[1];
        file.open(source);
        if (!file) {
            std::cerr << source << ": unable to open input file\n";
            return 2;
        }
        input = &file;
    }

    std::cout.imbue(std::locale::classic());
    std::cout << std::setprecision(std::numeric_limits<double>::max_digits10);
    std::string line;
    std::size_t line_number = 0;
    std::size_t records = 0;
    while (std::getline(*input, line)) {
        ++line_number;
        if (std::all_of(line.begin(), line.end(),
                        [](unsigned char ch) { return std::isspace(ch) != 0; })) {
            continue;
        }
        const auto parsed = calculator::parse_diagnostic_line(line);
        if (!parsed.pose) {
            std::cerr << source << ':' << line_number << ": " << parsed.error << '\n';
            return 1;
        }
        print_pose(*parsed.pose);
        ++records;
    }
    if (input->bad() || (input->fail() && !input->eof())) {
        std::cerr << source << ": input read failed\n";
        return 2;
    }
    if (records == 0) {
        std::cerr << source << ": no pose records found\n";
        return 1;
    }
    std::cout.flush();
    if (!std::cout) {
        std::cerr << "output write failed\n";
        return 2;
    }
    return 0;
}
