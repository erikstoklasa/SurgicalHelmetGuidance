#pragma once

#include <cmath>
#include <iterator>
#include <optional>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace feedback {

// Synthetic cues only. A replay without a script has no angular measurements.
struct Cue {
    glm::vec2 correction{0.0f};  // handle movement in the wearer's frame, degrees
    bool available = false;
    bool lost = false;
    // Keep the original error when rotating a table cue into the head frame.
    // Roundoff after rotation can otherwise change the color at a threshold.
    std::optional<float> tableError = std::nullopt;

    float error() const { return tableError ? *tableError : glm::length(correction); }
    bool aligned() const { return available && !lost && error() <= 2.0f; }
    glm::vec2 signal(bool push) const { return push ? -correction : correction; }
};

// Same world-space keyframes as tools/generate_presentation_demo.py.
inline Cue scriptedCue(float seconds, glm::quat head)
{
    const float normSquared = glm::dot(head, head);
    if (!std::isfinite(normSquared) || normSquared < 1e-8f)
        return {.lost = true};

    struct Keyframe {
        float time;
        glm::vec2 error;
    };
    static constexpr Keyframe keys[] = {
        {0, {-16, 12}}, {1.5f, {-16, 12}}, {3.5f, {-7, 6}}, {5.5f, {-2, 1}},
        {6.5f, {0, 0}}, {7.5f, {0, 0}}, {8.7f, {9, -6}}, {10.4f, {4, -3}},
        {11.5f, {0, 0}}, {15, {0, 0}}};

    glm::vec2 error{0};
    for (std::size_t i = 1; i < std::size(keys); ++i) {
        const auto &a = keys[i - 1], &b = keys[i];
        if (seconds <= b.time) {
            error = glm::mix(a.error, b.error, glm::smoothstep(a.time, b.time, seconds));
            break;
        }
    }
    const auto local = glm::inverse(glm::normalize(head)) * glm::vec3(error.x, 0, error.y);
    return {{-local.x, local.z}, true};
}

} // namespace feedback
