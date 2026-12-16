#pragma once

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <glm/gtc/quaternion.hpp>
#include "imgui.h"
#include "../core/scene.hpp"
#include "../core/tracking_diagnostics.hpp"

namespace controls {

inline bool beginTab(const char *label, std::string_view selected)
{
    if (!ImGui::BeginTabItem(label, nullptr, selected == label ? ImGuiTabItemFlags_SetSelected : 0))
        return false;
    ImGui::PushItemWidth(-116);
    return true;
}

inline void endTab()
{
    ImGui::PopItemWidth();
    ImGui::EndTabItem();
}

struct BodyEditor {
    uint32_t renameEditingId = 0;
    char renameBuffer[128] = {};

    void draw(Scene &scene, uint32_t &selectedBodyId,
              std::unordered_map<uint32_t, int> &trackerRoles,
              const std::unordered_set<uint32_t> &lostBodies, bool mock)
    {
        const char *roleNames[] = {
            "Unassigned",
            "Head",
            "Drill",
            "Target"};

        ImGui::SeparatorText("Trackers and models");
        if (!selectedBodyId)
            ImGui::TextDisabled("Select a tracker to assign a role or inspect its pose.");
        if (mock)
        {
            if (ImGui::Button("Add Body"))
                selectedBodyId = scene.addBody("New Body");

            ImGui::SameLine();

            ImGui::BeginDisabled(selectedBodyId == 0);

            if (ImGui::Button("Remove Selected"))
            {
                trackerRoles.erase(selectedBodyId);
                if (scene.removeBody(selectedBodyId))
                    selectedBodyId = 0;
            }
            ImGui::EndDisabled();
        }

        for (const auto &body : scene.getBodies())
        {
            const bool lost = lostBodies.contains(body.id);
            if (!body.visible && !lost)
                continue;

            int role = 0;

            if (auto it = trackerRoles.find(body.id);
                it != trackerRoles.end())
            {
                role = it->second;
            }

            std::string label = body.name + " [" + roleNames[role] + "]";
            if (lost)
            {
                label += body.visible ? " - Tracking lost" : " - Waiting";
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 190, 85, 255));
            }
            label += "###body" + std::to_string(body.id);
            if (ImGui::Selectable(label.c_str(), selectedBodyId == body.id))
                selectedBodyId = body.id;
            if (lost)
                ImGui::PopStyleColor();
        }

        ImGui::Separator();

        if (selectedBodyId != renameEditingId)
        {
            renameEditingId = selectedBodyId;

            if (RigidBody *body = scene.findBody(selectedBodyId))
            {
                std::snprintf(
                    renameBuffer,
                    sizeof(renameBuffer),
                    "%s",
                    body->name.c_str());
            }
            else
            {
                renameBuffer[0] = '\0';
            }
        }

        if (RigidBody *body = scene.findBody(selectedBodyId))
        {
            ImGui::InputText(
                "Name",
                renameBuffer,
                sizeof(renameBuffer));

            if (ImGui::Button("Rename") && renameBuffer[0] != '\0')
            {
                body->name = renameBuffer;
            }
        }

        if (scene.findBody(selectedBodyId))
        {
            ImGui::Separator();
            ImGui::Text("Scenario Assignment");

            int role = 0;

            if (auto it = trackerRoles.find(selectedBodyId);
                it != trackerRoles.end())
            {
                role = it->second;
            }

            if (ImGui::Combo(
                    "Role",
                    &role,
                    roleNames,
                    IM_ARRAYSIZE(roleNames)))
            {
                if (role == 0)
                {
                    trackerRoles.erase(selectedBodyId);
                }
                else
                {
                    for (auto &[id, assignedRole] : trackerRoles)
                    {
                        if (assignedRole == role)
                            assignedRole = 0;
                    }

                    trackerRoles[selectedBodyId] = role;
                }
            }
        }

        ImGui::Separator();
    }
};

inline void trackingPanel(Scene &scene, uint32_t selectedBodyId,
                          const TrackingFrame &latestFrame, const TrackingDiagnostics &diagnostics,
                          const std::unordered_set<uint32_t> &lostBodies,
                          const std::unordered_map<uint32_t, uint32_t> *csv)
{
    ImGui::Text("Tracking rate (estimated)   %.1f Hz", diagnostics.getFrameRateHz());
    ImGui::Text("Lost or waiting   %zu", lostBodies.size());
    ImGui::Text("Source: %s", csv ? "CSV" : "MOCK");
    ImGui::Text("Frame: %u", latestFrame.frameNumber);
    ImGui::Text("Time: %.3f s", latestFrame.timestampSeconds);
    ImGui::Text("Tracked bodies: %td",
                std::count_if(latestFrame.rigidBodies.begin(), latestFrame.rigidBodies.end(),
                              [](const auto &body) { return body.trackingValid; }));

    // Body Inspector - quaternion and position

    ImGui::Separator();
    ImGui::Text("Body Inspector");

    const TrackedRigidBody *selected = nullptr;

    for (const auto &body : latestFrame.rigidBodies)
    {
        if ((csv ? csv->at(body.id) : body.id) == selectedBodyId)
        {
            selected = &body;
            break;
        }
    }

    if (lostBodies.contains(selectedBodyId))
    {
        const auto *body = scene.findBody(selectedBodyId);
        ImGui::TextWrapped("%s", body && body->visible
            ? "Tracking lost. Showing the last valid pose."
            : "Waiting for the first valid pose.");
    }
    else if (selected)
    {
        ImGui::Text("ID: %u", selected->id);
        ImGui::Text("Tracking: %s",
                    selected->trackingValid ? "VALID" : "INVALID");

        ImGui::Text("Mean Error: %.6f", selected->meanError);

        if (selected->trackingValid)
        {
            const auto &p = selected->position;
            const auto &r = selected->rotation;

            ImGui::Text("Position (m)");
            ImGui::Text("X: %.4f  Y: %.4f  Z: %.4f",
                        p.x, p.y, p.z);

            ImGui::Text("Quaternion (w, x, y, z)");
            ImGui::Text("%.4f  %.4f  %.4f  %.4f",
                        r.w, r.x, r.y, r.z);

            glm::quat q(r.w, r.x, r.y, r.z);

            if (glm::dot(q, q) > 1e-8f)
            {
                glm::vec3 euler = glm::degrees(
                    glm::eulerAngles(glm::normalize(q)));

                ImGui::Text("Euler XYZ (deg)");
                ImGui::Text("X: %.2f  Y: %.2f  Z: %.2f",
                            euler.x, euler.y, euler.z);
            }
        }

        ImGui::Separator();
        ImGui::Text("Movement Diagnostics");

        const BodyDiagnostics *stats = diagnostics.get(selected->id);

        if (stats)
        {
            if (stats->valid)
            {
                ImGui::Text(
                    "Speed: %.2f mm/s",
                    stats->speedMps * 1000.0f);
            }
            else
            {
                ImGui::TextDisabled("Speed: unavailable");
            }

            if (!stats->speedHistory.empty())
            {
                ImGui::PlotLines(
                    "Speed history (m/s)",
                    stats->speedHistory.data(),
                    static_cast<int>(stats->speedHistory.size()),
                    0,
                    nullptr,
                    0.0f,
                    FLT_MAX,
                    ImVec2(0, 80));
            }
        }
    }
    else
    {
        ImGui::TextDisabled("Select a tracker in Scene to inspect its pose.");
    }
}

} // namespace controls
