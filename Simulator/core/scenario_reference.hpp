#pragma once

#include <cmath>
#include <glm/glm.hpp>

struct ScenarioReference {
    float yawDeg = 0.0f;
    float elevationDeg = 0.0f;
    float depthMm = 50.0f;
    bool visible = true;

    glm::vec3 localDirection() const {
        const float yaw = glm::radians(yawDeg);
        const float elevation = glm::radians(elevationDeg);
        return {std::sin(yaw) * std::cos(elevation),
                std::sin(elevation),
                std::cos(yaw) * std::cos(elevation)};
    }

    glm::vec3 depthEndpoint(const glm::vec3& entry, const glm::vec3& inward) const {
        return entry + inward * (depthMm * 0.001f);
    }
};
