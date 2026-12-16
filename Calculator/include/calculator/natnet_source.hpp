#pragma once

#include "calculator/input_settings.hpp"
#include "calculator/tracking_frame.hpp"

#include <chrono>
#include <memory>
#include <optional>

namespace calculator {

class NatNetSource {
public:
    NatNetSource();
    ~NatNetSource();
    void connect(const NetworkSettings& settings);
    void disconnect();
    std::optional<TrackingFrame> wait_next(std::chrono::milliseconds timeout);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
