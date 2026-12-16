
#pragma once

#include "../core/tracking_frame.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

class CSVPlayback {
public:
    explicit CSVPlayback(const std::vector<TrackingFrame>& frames)
        : frames(frames) {
        for (const auto& frame : frames)
            for (const auto& body : frame.rigidBodies)
                if (body.trackingValid)
                    poses[body.id].push_back({frame.timestampSeconds, &body});
    }

    bool playing = true;
    float speed = 1.0f;
    double time = 0.0;

    double duration() const {
        if (frames.size() < 2)
            return 0.0;

        return frames.back().timestampSeconds
             - frames.front().timestampSeconds;
    }

    void update(double dt) {
        if (!playing || duration() <= 0.0)
            return;

        time += std::max(0.0, dt) * speed;

        if (time > duration())
            time = std::fmod(time, duration());
    }

    const TrackingFrame* currentFrame() const {
        if (frames.empty())
            return nullptr;

        double timestamp = frames.front().timestampSeconds + time;

        auto it = std::upper_bound(
            frames.begin(),
            frames.end(),
            timestamp,
            [](double t, const TrackingFrame& frame) {
                return t < frame.timestampSeconds;
            }
        );

        if (it == frames.begin())
            return &frames.front();

        return &*(it - 1);
    }

    // Display only. A seek or loop must never hold a pose from a later frame.
    const TrackedRigidBody* lastValidPose(uint32_t id) const {
        auto it = poses.find(id);
        if (it == poses.end())
            return nullptr;

        const auto& samples = it->second;
        auto next = std::upper_bound(
            samples.begin(), samples.end(), frames.front().timestampSeconds + time,
            [](double t, const Sample& sample) { return t < sample.timestamp; });
        return next == samples.begin() ? nullptr : (next - 1)->pose;
    }

private:
    struct Sample {
        double timestamp;
        const TrackedRigidBody* pose;
    };

    const std::vector<TrackingFrame>& frames;
    std::unordered_map<uint32_t, std::vector<Sample>> poses;
};
