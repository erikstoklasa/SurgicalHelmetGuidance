#pragma once

#include "imgui.h"
#include "../core/led_feedback.hpp"

inline void drawLedOverlay(const feedback::LedSettings &settings, feedback::Cue cue,
                           bool push, float seconds, ImVec2 pos, ImVec2 size)
{
    using namespace feedback;
    if (!settings.enabled || cue.lost || size.x < 160 || size.y < 140 ||
        (settings.pattern == Pattern::Guidance && settings.style == Concept::Dark && cue.aligned()))
        return;

    // Retain a bright default without clipping the upper end of the slider.
    const float brightness = settings.brightness <= 45
        ? .82f * std::sqrt(settings.brightness / 45.f)
        : .82f + .18f * (settings.brightness - 45) / 155.f;
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect(pos, {pos.x + size.x, pos.y + size.y}, true);
    for (Edge edge : {Top, Bottom, Left, Right}) {
        if (!settings.uses(edge))
            continue;
        const int n = settings.count[edge];
        const bool horizontal = edge == Top || edge == Bottom;
        const float step = ((horizontal ? size.x : size.y) - 80) / n;
        const float half = glm::min(11.f, step * .36f);
        const float w = horizontal ? half : 5, h = horizontal ? 5 : half;
        for (int i = 0; i < n; ++i) {
            const float along = 40 + (i + .5f) * step;
            const float x = pos.x + (horizontal ? along : edge == Left ? 12 : size.x - 12);
            const float y = pos.y + (horizontal ? (edge == Top ? 12 : size.y - 12) : size.y - along);
            auto box = [&](float margin, ImU32 color) {
                draw->AddRectFilled({x - w - margin, y - h - margin},
                                    {x + w + margin, y + h + margin}, color, 2 + margin * .6f);
            };
            const glm::vec3 rgb = ledPixel(settings, cue, push, edge, i, seconds);
            const bool lit = glm::dot(rgb, rgb) > 0;
            auto color = [&](float alpha) {
                return ImGui::ColorConvertFloat4ToU32({rgb.r / 255, rgb.g / 255, rgb.b / 255, alpha});
            };
            if (lit && settings.diffuser > 0) {
                for (int layer = 6; layer > 0; --layer)
                    box(settings.diffuser * layer / 6.f, color(brightness * (7 - layer) * .009f));
            }
            if (lit)
                box(1.f, IM_COL32(7, 12, 19, 155));
            box(0, lit ? color(brightness) : IM_COL32(46, 53, 63, 180));
        }
    }
    draw->PopClipRect();
}
