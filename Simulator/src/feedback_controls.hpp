#pragma once

#include <cstdio>
#include "audio_player.hpp"
#include "led_panel.hpp"
#include "../core/practice.hpp"

namespace controls {

inline void hint(const char *text)
{
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", text);
}

inline void note(const char *text)
{
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s", text);
    ImGui::PopTextWrapPos();
}

template<typename Enum>
bool combo(const char *label, Enum &value, const char *names)
{
    int index = static_cast<int>(value);
    if (!ImGui::Combo(label, &index, names))
        return false;
    value = static_cast<Enum>(index);
    return true;
}

// Keep the HTML's five-unit increments while displaying the value in its own units.
inline bool sliderByFive(const char *label, int &value, int low, int high, bool percent = false)
{
    int step = value / 5;
    char text[16];
    std::snprintf(text, sizeof(text), "%d%s", value, percent ? "%%" : "");
    if (!ImGui::SliderInt(label, &step, low / 5, high / 5, text, ImGuiSliderFlags_NoInput))
        return false;
    value = step * 5;
    return true;
}

inline void ledPanel(feedback::LedSettings &s, bool &push)
{
    using namespace feedback;
    const auto previousLayout = s.layout;
    const auto previousStyle = s.style;
    const bool previousPush = push;
    ImGui::Checkbox("Show LEDs", &s.enabled);
    ImGui::Separator();
    if (ImGui::RadioButton("Pull toward light", !push))
        push = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Push away from light", push))
        push = true;
    hint("Also reverses stereo cues.");
    combo("Layout", s.layout, "Four directions\0Top + sides\0Bottom + sides\0Solid zones\0");
    combo("Feedback", s.style,
          "Standard colors\0Monochrome\0Dark on target\0Brightness\0Moving marquee\0");
    if (previousLayout != s.layout || previousStyle != s.style || previousPush != push)
        s.pattern = Pattern::Guidance;
    if (s.layout == Layout::Brow || s.layout == Layout::Bottom)
        note("The horizontal strip shows left/right. The sides show up/down.");
    else if (s.layout == Layout::Solid)
        note(s.style == Concept::Marquee ? "Solid zones stay static in marquee mode."
                                         : "Each strip lights as one zone.");
    else
        note("Lit strips show direction relative to the wearer.");
    if (s.style == Concept::Dark)
        note("LEDs go dark within 2 degrees of the target.");
    else if (s.style == Concept::Brightness)
        note("The closer you get, the brighter the LEDs.");

    ImGui::Separator();
    sliderByFive("Brightness", s.brightness, 5, 200);
    ImGui::SliderInt("Diffuser", &s.diffuser, 0, 24, "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SeparatorText("Strip preview");
    if (combo("Pattern", s.pattern,
              "Guidance\0Identify strips\0Rainbow\0All off\0All green\0All red\0"
              "Top amber\0Bottom amber\0Left amber\0Right amber\0"))
        s.enabled = true;
    if (s.pattern != Pattern::Guidance && ImGui::Button("Resume guidance"))
        s.pattern = Pattern::Guidance;
    if (s.pattern == Pattern::Identify)
        ImGui::TextDisabled("White marks the first LED.");
    else if (s.pattern != Pattern::Guidance)
        note("Test patterns ignore head and drill movement.");
    const char *names[] = {"Top", "Bottom", "Left", "Right"};
    for (int i = 0; i < 4; ++i) {
        ImGui::PushID(i);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 164);
        ImGui::SliderInt(names[i], &s.count[i], 1, 32, "%d LEDs", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine(ImGui::GetWindowWidth() - 102);
        ImGui::Checkbox("Reverse", &s.reversed[i]);
        hint("Reverse the test pattern order.");
        ImGui::PopID();
    }
}

inline void shortcuts(AudioPlayer &audio, Practice *practice)
{
    using namespace feedback;
    if (ImGui::IsKeyPressed(ImGuiKey_0, false)) audio.select(Mode::Off);
    if (ImGui::IsKeyPressed(ImGuiKey_A, false)) audio.select(Mode::Pulse);
    if (ImGui::IsKeyPressed(ImGuiKey_B, false)) audio.select(Mode::Pitch);
    if (ImGui::IsKeyPressed(ImGuiKey_C, false)) audio.select(Mode::Stereo);
    if (practice && ImGui::IsKeyPressed(ImGuiKey_T, false))
        practice->lost = !practice->lost;
}

inline void audioPanel(AudioPlayer &audio, Practice *practice, bool replayLost)
{
    using namespace feedback;
    auto mode = audio.mode;
    if (combo("Audio mode", mode, "0   Off\0A   Pulse\0B   Pulse and pitch\0C   Stereo direction\0"))
        audio.select(mode);
    if (audio.mode == Mode::Off)
        note("Choose a mode to preview an approach to the target.");
    else if (audio.mode == Mode::Pulse)
        note("Pulses speed up as you approach the target.");
    else if (audio.mode == Mode::Pitch)
        note("Left/right error sets pitch. Up/down error sets the pulse rate.");
    else if (audio.mode == Mode::Stereo)
        note("Listen left or right. High means up, low means down.");
    int percent = int(std::lround(100 * audio.volume));
    if (sliderByFive("Volume", percent, 0, 100, true))
        audio.volume = percent / 100.f;
    if (!audio.error.empty())
        ImGui::TextWrapped("Audio unavailable. %s", audio.error.c_str());
    if (practice)
        ImGui::Checkbox("Simulate tracking loss (T)", &practice->lost);
    ImGui::BeginDisabled(audio.mode == Mode::Off || (practice ? practice->lost : replayLost));
    if (ImGui::Button(audio.previewing() ? "Stop preview" : "Preview sweep"))
        audio.togglePreview(ImGui::GetTime());
    ImGui::EndDisabled();
    ImGui::SameLine();
    constexpr const char *phases[] = {"Idle", "Off target", "Approaching", "Aligned", "Tracking lost"};
    ImGui::TextDisabled("%s", phases[int(audio.phase())]);
}

enum class Drag { Handle, Target, Head };

inline void table(Practice &p, Drag &drag)
{
    const auto origin = ImGui::GetCursorScreenPos();
    const float side = glm::min(208.f, ImGui::GetContentRegionAvail().x);
    const ImVec2 center{origin.x + side / 2, origin.y + side / 2};
    const float scale = side * .34f / 18, radius = side * .39f;
    const auto point = [&](glm::vec2 angles) {
        return ImVec2(center.x + scale * angles.x, center.y - scale * angles.y);
    };
    const auto head = [&]() {
        const float angle = glm::radians(p.yaw);
        return ImVec2(center.x + radius * std::sin(angle), center.y + radius * std::cos(angle));
    };

    ImGui::InvisibleButton("##table", {side, side}, ImGuiButtonFlags_MouseButtonLeft |
                           ImGuiButtonFlags_MouseButtonRight);
    const ImVec2 mouse = ImGui::GetMousePos();
    if (ImGui::IsItemActivated()) {
        auto near = [&](ImVec2 v) { return std::hypot(mouse.x - v.x, mouse.y - v.y) < 12; };
        if (!p.hideTarget && ImGui::IsMouseDown(ImGuiMouseButton_Right))
            drag = Drag::Target;
        else if (near(head()))
            drag = Drag::Head;
        else if (!p.hideTarget && near(point(p.target)) && !near(point(p.handle)))
            drag = Drag::Target;
        else
            drag = Drag::Handle;
    }
    if (ImGui::IsItemActive() && !p.lost) {
        const float x = mouse.x - center.x, y = mouse.y - center.y;
        const glm::vec2 tilt{x / scale, -y / scale};
        if (drag == Drag::Target && !p.hideTarget)
            p.target = glm::clamp(tilt, -15.f, 15.f);
        if (drag == Drag::Head)
            p.yaw = std::round(glm::degrees(std::atan2(x, y)));
        if (drag == Drag::Handle)
            p.handle = glm::clamp(tilt, -17.5f, 17.5f);
    }

    auto *draw = ImGui::GetWindowDrawList();
    const ImU32 grid = IM_COL32(53, 73, 91, 255);
    const ImU32 green = IM_COL32(63, 227, 168, 255);
    const ImU32 rose = IM_COL32(255, 103, 113, 255);
    const ImU32 blue = IM_COL32(86, 185, 255, 255);
    draw->AddRectFilled(origin, {origin.x + side, origin.y + side}, IM_COL32(12, 14, 18, 225), 2);
    draw->AddCircle(center, radius, grid, 80, 2);
    for (int deg : {5, 10, 15}) {
        draw->AddCircle(center, scale * deg, grid, 64);
        draw->AddText({center.x + 3, center.y - scale * deg + 1}, IM_COL32(116, 128, 140, 200),
                      deg == 5 ? "5" : deg == 10 ? "10" : "15");
    }
    constexpr ImU32 label = IM_COL32(156, 169, 181, 255);
    draw->AddText({center.x - 3, origin.y + 1}, label, "N");
    draw->AddText({center.x - 3, origin.y + side - 14}, label, "S");
    draw->AddText({origin.x + 2, center.y - 6}, label, "W");
    draw->AddText({origin.x + side - 9, center.y - 6}, label, "E");
    draw->AddLine(point({-18, 0}), point({18, 0}), grid);
    draw->AddLine(point({0, -18}), point({0, 18}), grid);
    draw->AddLine(center, point(p.handle), rose, 2);
    if (!p.hideTarget) {
        draw->AddLine(center, point(p.target), green, 2);
        draw->AddCircle(point(p.target), scale * 2, green, 30, 2);
    }
    draw->AddCircleFilled(point(p.handle), 6, rose, 24);
    const ImVec2 h = head();
    draw->AddCircleFilled(h, 6, blue, 24);
    draw->AddCircle(h, 8, blue, 24);
    draw->AddLine(h, {h.x + (center.x - h.x) * .17f, h.y + (center.y - h.y) * .17f}, blue, 2);
}

inline const char *yawFormat(float yaw)
{
    if (std::abs(yaw) <= 22) return "%.0f deg (South)";
    if (std::abs(yaw - 90) <= 22) return "%.0f deg (East)";
    if (std::abs(yaw + 90) <= 22) return "%.0f deg (West)";
    if (std::abs(yaw) >= 158) return "%.0f deg (North)";
    return "%.0f deg";
}

inline void practicePanel(Practice &p, ScenarioReference &reference, Drag &drag,
                          feedback::LedSettings &leds, bool followHead)
{
    ImGui::Checkbox("Simulate tracking loss (T)", &p.lost);
    ImGui::BeginDisabled(p.lost);
    ImGui::SameLine();
    ImGui::Checkbox("Hide target", &p.hideTarget);
    ImGui::Separator();
    note(p.hideTarget ? "Use the cues to align the handle with the hidden target."
                      : "Move the red handle into the green ring.");
    table(p, drag);
    bool resume = ImGui::IsItemActivated();
    if (ImGui::GetContentRegionAvail().x >= 350)
        ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextColored({1, .41f, .45f, 1}, "Handle");
    ImGui::SameLine();
    ImGui::TextDisabled("Drag");
    ImGui::TextColored({.25f, .89f, .66f, 1}, "Target");
    ImGui::SameLine();
    ImGui::TextDisabled("Right-drag");
    ImGui::TextColored({.34f, .73f, 1, 1}, "Head");
    ImGui::SameLine();
    ImGui::TextDisabled("Drag ring");
    ImGui::TextDisabled("Lock at 2 deg or less");
    ImGui::Spacing();
    if (ImGui::Button("Random error", {128, 0})) {
        p.randomize();
        resume = true;
    }
    if (ImGui::Button("Snap aligned", {128, 0})) {
        p.snapAligned();
        resume = true;
    }
    if (ImGui::Button("Rotate +90 deg", {128, 0})) {
        p.quarterTurn();
        resume = true;
    }
    if (ImGui::Button("Reset exercise", {128, 0})) {
        p = {};
        reference = {};
        resume = true;
    }
    if (followHead && ImGui::Button("Aim at drill", {128, 0}))
        p.aimAtDrill();
    ImGui::EndGroup();
    resume |= ImGui::SliderFloat("Head yaw", &p.yaw, -180, 180, yawFormat(p.yaw), ImGuiSliderFlags_AlwaysClamp);
    resume |= ImGui::SliderFloat("Head roll", &p.roll, -35, 35, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
    if (resume)
        leds.pattern = feedback::Pattern::Guidance;
    ImGui::SliderFloat("Head distance", &p.headDistance, .60f, 1.50f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
    hint("Move toward or away from the target at the same height.");
    ImGui::SliderFloat("Head height", &p.headHeight, .45f, 1.50f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
    hint("Move up or down above the table without changing distance.");
    ImGui::Separator();
    ImGui::BeginDisabled(p.hideTarget);
    ImGui::Checkbox("Show 3D reference", &reference.visible);
    ImGui::SliderFloat("Depth", &reference.depthMm, 1, 200, "%.1f mm", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
}

inline void status(ImVec2 pos, ImVec2 size, feedback::Cue cue, bool scripted,
                   bool testing, const char *cameraWarning)
{
    char message[128] = {};
    if (cue.lost)
        std::snprintf(message, sizeof(message), "Tracking lost");
    else if (cameraWarning)
        std::snprintf(message, sizeof(message), "%s", cameraWarning);
    else if (testing)
        std::snprintf(message, sizeof(message), "LED test");
    else if (!cue.available)
        return;
    else if (cue.aligned())
        std::snprintf(message, sizeof(message), "%s%.1f deg   Aligned", scripted ? "Demo   " : "", cue.error());
    else {
        const auto v = cue.correction;
        const char *vertical = v.y > 1.2f ? "forward" : v.y < -1.2f ? "back" : "";
        const char *side = v.x > 1.2f ? "right" : v.x < -1.2f ? "left" : "";
        std::snprintf(message, sizeof(message), "%s%.1f deg   Move %s%s%s",
                      scripted ? "Demo   " : "", cue.error(),
                      vertical, *vertical && *side ? " and " : "", side);
    }
    const ImVec2 at{pos.x + size.x - ImGui::CalcTextSize(message).x - 32, pos.y + 32};
    auto *draw = ImGui::GetBackgroundDrawList();
    const auto color = cue.lost || cameraWarning ? IM_COL32(255, 190, 85, 255) :
                       cue.aligned() ? IM_COL32(90, 225, 141, 255) : IM_COL32(220, 220, 220, 240);
    draw->AddText({at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 225), message);
    draw->AddText(at, color, message);
}

} // namespace controls
