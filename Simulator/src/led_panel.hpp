
#pragma once

#include "imgui.h"
#include <algorithm>
#include <cmath>

inline void drawLedOverlay(int pattern, bool visible)
{
    if (!visible)
        return;

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 p = viewport->Pos;
    ImVec2 s = viewport->Size;

    if (s.x < 240 || s.y < 180)
        return;

    ImDrawList* draw = ImGui::GetForegroundDrawList(viewport);

    const ImU32 off = IM_COL32(55, 60, 70, 255);
    const ImU32 green = IM_COL32(40, 230, 90, 255);
    const ImU32 amber = IM_COL32(255, 180, 25, 255);
    const ImU32 red = IM_COL32(255, 55, 45, 255);

    auto ledColor = [&](int edge) -> ImU32 {
        if (pattern == 1) return green;
        if (pattern == 6) return red;

        if ((pattern == 2 && edge == 3) ||
            (pattern == 3 && edge == 1) ||
            (pattern == 4 && edge == 0) ||
            (pattern == 5 && edge == 2))
            return amber;

        return off;
    };

    auto led = [&](float x, float y,
                   float halfW, float halfH,
                   ImU32 color) {
        draw->AddRectFilled(
            ImVec2(x - halfW - 2, y - halfH - 2),
            ImVec2(x + halfW + 2, y + halfH + 2),
            IM_COL32(15, 20, 27, 220),
            3.0f
        );

        draw->AddRectFilled(
            ImVec2(x - halfW, y - halfH),
            ImVec2(x + halfW, y + halfH),
            color,
            2.0f
        );
    };

    constexpr int horizontalCount = 12;
    constexpr int verticalCount = 7;

    for (int i = 0; i < horizontalCount; ++i) {
        float t = (i + 0.5f) / horizontalCount;
        float x = p.x + 40.0f + t * (s.x - 80.0f);

        led(x, p.y + 10.0f, 12, 5, ledColor(0));
        led(x, p.y + s.y - 10.0f, 12, 5, ledColor(2));
    }

    for (int i = 0; i < verticalCount; ++i) {
        float t = (i + 0.5f) / verticalCount;
        float y = p.y + 45.0f + t * (s.y - 90.0f);

        led(p.x + 10.0f, y, 5, 12, ledColor(3));
        led(p.x + s.x - 10.0f, y, 5, 12, ledColor(1));
    }
}


inline void drawGuidanceLedOverlay(
    float errorXDeg,
    float errorYDeg,
    float timeSeconds,
    bool visible)
{
    if (!visible)
        return;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetForegroundDrawList(vp);

    const ImVec2 p = vp->Pos;
    const ImVec2 s = vp->Size;

    if (s.x < 300.0f || s.y < 220.0f)
        return;

    constexpr int horizontalCount = 13;
    constexpr int verticalCount = 9;

    constexpr float lockThreshold = 2.0f;

    const float totalError = std::sqrt(
        errorXDeg * errorXDeg +
        errorYDeg * errorYDeg
    );

    const bool aligned = totalError <= lockThreshold;

    ImU32 activeColor;

    if (aligned) {
        activeColor = IM_COL32(30, 225, 110, 255);
    } else if (totalError > 10.0f) {
        activeColor = IM_COL32(255, 75, 60, 255);
    } else if (totalError > 5.0f) {
        activeColor = IM_COL32(255, 180, 35, 255);
    } else {
        activeColor = IM_COL32(45, 195, 245, 255);
    }

    const float pulse =
        0.92f + 0.08f * std::sin(timeSeconds * 5.0f);

    auto led = [&](float x, float y,
                   float halfW, float halfH,
                   bool lit, bool center)
    {
        const ImVec2 a(x - halfW, y - halfH);
        const ImVec2 b(x + halfW, y + halfH);

        // Dim housing remains visible when LED is off.
        draw->AddRectFilled(
            ImVec2(a.x - 2, a.y - 2),
            ImVec2(b.x + 2, b.y + 2),
            IM_COL32(12, 18, 26, 210),
            3.0f
        );

        if (!lit) {
            draw->AddRectFilled(
                a, b,
                IM_COL32(46, 53, 63, 180),
                2.0f
            );
            return;
        }

        // Soft glow outside the LED.
        const float glow = center ? 9.0f : 6.0f;

        draw->AddRectFilled(
            ImVec2(a.x - glow, a.y - glow),
            ImVec2(b.x + glow, b.y + glow),
            IM_COL32(
                (activeColor >> IM_COL32_R_SHIFT) & 255,
                (activeColor >> IM_COL32_G_SHIFT) & 255,
                (activeColor >> IM_COL32_B_SHIFT) & 255,
                28
            ),
            7.0f
        );

        const int alpha = static_cast<int>(
            235.0f * pulse
        );

        const ImU32 color =
            (activeColor & ~IM_COL32_A_MASK) |
            (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT);

        draw->AddRectFilled(a, b, color, 2.0f);
    };

    auto drawStrip = [&](int edge, int count, float axisError)
    {
        const int mid = count / 2;

        const bool active = aligned ||
            (axisError > lockThreshold);

        // More angular error illuminates a wider sector.
        const float normalized =
            std::clamp(axisError / 16.0f, 0.0f, 1.0f);

        const int span = aligned
            ? 1
            : 1 + static_cast<int>(
                normalized * static_cast<float>(mid - 1)
            );

        for (int i = 0; i < count; ++i) {
            const float t =
                (static_cast<float>(i) + 0.5f) / count;

            float x = 0.0f;
            float y = 0.0f;
            float hw = 0.0f;
            float hh = 0.0f;

            if (edge == 0 || edge == 2) {
                x = p.x + 40.0f + t * (s.x - 80.0f);
                y = edge == 0
                    ? p.y + 12.0f
                    : p.y + s.y - 12.0f;

                hw = 11.0f;
                hh = 5.0f;
            } else {
                x = edge == 3
                    ? p.x + 12.0f
                    : p.x + s.x - 12.0f;

                y = p.y + 40.0f + t * (s.y - 80.0f);

                hw = 5.0f;
                hh = 11.0f;
            }

            const bool nearCenter = std::abs(i - mid) <= 1;
            const bool lit = active &&
                (aligned
                    ? nearCenter
                    : std::abs(i - mid) <= span);

            led(x, y, hw, hh, lit, nearCenter);
        }
    };

    // Same cardinal strip arrangement as the HTML prototype.
    // Demo convention: X is horizontal, Y is vertical.
    drawStrip(0, horizontalCount,  errorYDeg); // Top
    drawStrip(2, horizontalCount, -errorYDeg); // Bottom
    drawStrip(3, verticalCount,   -errorXDeg); // Left
    drawStrip(1, verticalCount,    errorXDeg); // Right
}
