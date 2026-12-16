#pragma once

#include <cmath>
#include <optional>
#include <unordered_map>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include "scene.hpp"

struct HelmetView {
    uint32_t headId;
    glm::mat4 view;
};

// The head model faces local +Z, with +Y up. Apply any downward viewing
// angle in that frame so the camera also follows the wearer's roll.
inline std::optional<HelmetView> helmetView(
    const Scene &scene, const std::unordered_map<uint32_t, int> &roles, float tiltDeg)
{
    for (const auto &body : scene.getBodies()) {
        const auto role = roles.find(body.id);
        if (!body.visible || role == roles.end() || role->second != 1)
            continue;

        const auto &r = body.rotation;
        const glm::quat q(r.w, r.x, r.y, r.z);
        const float norm = glm::dot(q, q);
        if (!std::isfinite(norm) || norm < 1e-8f)
            return std::nullopt;

        const auto &p = body.position;
        const glm::vec3 eye(p.x, p.y, p.z);
        const auto frame = glm::normalize(q) *
                           glm::angleAxis(glm::radians(tiltDeg), glm::vec3(1, 0, 0));
        const auto forward = frame * glm::vec3(0, 0, 1);
        const auto up = frame * glm::vec3(0, 1, 0);
        return HelmetView{body.id, glm::lookAt(eye, eye + forward, up)};
    }
    return std::nullopt;
}
