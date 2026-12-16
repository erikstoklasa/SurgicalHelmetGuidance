#pragma once

#include <random>
#include <unordered_map>
#include "feedback.hpp"
#include "scene.hpp"
#include "scenario_reference.hpp"

// Table coordinates follow the prototype: right is +X, forward is -Z.
// The handle tilts about a fixed tip. The target denotes the desired handle tilt.
struct Practice {
    glm::vec2 handle{-7.5f, -6.0f};
    glm::vec2 target{4.5f, 5.5f};
    float yaw = 0;
    float tilt = 40;
    float roll = 0;
    float headDistance = .77f; // horizontal distance from the entry point, metres
    float headHeight = .87f;   // world Y above the table, metres
    bool lost = false;
    bool hideTarget = false;

    feedback::Cue cue() const
    {
        if (lost)
            return {.lost = true};
        const auto delta = target - handle;
        const float angle = glm::radians(-yaw - roll);
        const float c = std::cos(angle), s = std::sin(angle);
        return {.correction = {c * delta.x - s * delta.y, s * delta.x + c * delta.y},
                .available = true, .tableError = glm::length(delta)};
    }

    void aimAtDrill()
    {
        // Frame the middle of the work area without moving the head or tool.
        tilt = glm::degrees(std::atan2(headHeight - .22f, headDistance));
    }

    void snapAligned()
    {
        // The prototype demonstrates the lock tolerance with a 0.5 degree residual.
        handle = target + glm::vec2(.4f, -.3f);
    }

    void quarterTurn()
    {
        yaw = std::fmod(yaw + 270.f, 360.f) - 180.f;
    }

    void randomize()
    {
        static std::mt19937 rng{std::random_device{}()};
        const float angle = std::uniform_real_distribution<float>(0, 6.2831853f)(rng);
        glm::vec2 offset = std::uniform_real_distribution<float>(6, 16)(rng)
                         * glm::vec2(std::cos(angle), std::sin(angle));
        // Reflect at the edge so a corner target cannot yield a tiny error.
        for (int i = 0; i < 2; ++i)
            if (std::abs(target[i] + offset[i]) > 16.f)
                offset[i] = -offset[i];
        handle = target + offset;
    }

    static glm::vec3 inward(glm::vec2 tilt)
    {
        const auto slope = glm::tan(glm::radians(tilt));
        return glm::normalize(glm::vec3(-slope.x, -1.0f, slope.y));
    }
};

// Kept separate so trial edits never replace tracker assignments or replay poses.
struct PracticeScene {
    Scene scene;
    const uint32_t head = scene.addBody("Head");
    const uint32_t drill = scene.addBody("Drill");
    const uint32_t target = scene.addBody("Target");
    const std::unordered_map<uint32_t, int> roles{{head, 1}, {drill, 2}, {target, 3}};
    ScenarioReference reference;

    void update(const Practice &p)
    {
        if (p.lost)
            return;
        auto pose = [&](uint32_t id, glm::vec3 position, glm::quat q) {
            auto *body = scene.findBody(id);
            body->position = {position.x, position.y, position.z};
            body->rotation = {q.w, q.x, q.y, q.z};
        };

        const auto yaw = glm::angleAxis(glm::radians(p.yaw), glm::vec3(0, 1, 0));
        // Roll about the line of sight after looking down at the table.
        // The model faces +Z, so the wearer's right is local -X.
        const auto tilt = glm::angleAxis(glm::radians(p.tilt), glm::vec3(1, 0, 0));
        const auto roll = glm::angleAxis(glm::radians(-p.roll), glm::vec3(0, 0, 1));
        pose(head, yaw * glm::vec3(0, p.headHeight, p.headDistance),
             yaw * glm::angleAxis(glm::radians(180.0f), glm::vec3(0, 1, 0)) * tilt * roll);

        const glm::vec3 entry{0, 0.006f, 0};
        const auto surface = glm::angleAxis(glm::radians(-90.0f), glm::vec3(1, 0, 0));
        pose(target, entry, surface);
        scene.findBody(target)->visible = !p.hideTarget;
        const auto local = glm::inverse(surface) * Practice::inward(p.target);
        reference.yawDeg = glm::degrees(std::atan2(local.x, local.z));
        reference.elevationDeg = glm::degrees(std::asin(local.y));

        constexpr float tipOffset = 0.353f * 0.80f; // visual model and viewport scale
        const auto d = Practice::inward(p.handle);
        pose(drill, entry - tipOffset * d, glm::quat(glm::vec3(0, 0, 1), d));
    }
};
