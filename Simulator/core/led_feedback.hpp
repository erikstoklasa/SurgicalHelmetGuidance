#pragma once

#include <array>
#include "feedback.hpp"

namespace feedback {

enum class Layout { Cardinal, Brow, Bottom, Solid };
enum class Concept { Standard, Mono, Dark, Brightness, Marquee };
enum class Pattern { Guidance, Identify, Rainbow, Off, Green, Red, Top, Bottom, Left, Right };
enum Edge { Top, Bottom, Left, Right };

struct LedSettings {
    bool enabled = true;
    Layout layout = Layout::Cardinal;
    Concept style = Concept::Standard;
    Pattern pattern = Pattern::Guidance;
    std::array<int, 4> count{11, 11, 7, 7};
    std::array<bool, 4> reversed{false, false, false, true};
    int brightness = 45;
    int diffuser = 8;

    bool uses(Edge edge) const
    {
        return pattern != Pattern::Guidance ||
               !((layout == Layout::Brow && edge == Bottom) ||
                 (layout == Layout::Bottom && edge == Top));
    }
};

inline constexpr glm::vec3 green{16, 185, 129}, cyan{56, 189, 248};
inline constexpr glm::vec3 amber{245, 158, 11}, red{244, 63, 94};

inline glm::vec3 errorColor(float error)
{
    return error <= 2 ? green : error <= 5.5f ? cyan : error <= 10.5f ? amber : red;
}

inline glm::vec3 zoneColor(float error)
{
    constexpr glm::vec3 near{16, 210, 60}, middle{250, 204, 21}, far{244, 50, 50};
    if (error <= 6.5f)
        return glm::mix(near, middle, glm::clamp((error - 2) / 4.5f, 0.f, 1.f));
    return glm::mix(middle, far, glm::min((error - 6.5f) / 7.5f, 1.f));
}

inline glm::vec3 testPixel(Pattern pattern, Edge edge, int index, float seconds)
{
    constexpr glm::vec3 colors[] = {{0, 226, 255}, {240, 40, 223}, amber, green};
    switch (pattern) {
    case Pattern::Identify:
        return index == 0 ? glm::vec3(255) : colors[edge];
    case Pattern::Rainbow:
        return 127.5f * (1.0f + glm::cos(glm::vec3(0, -2.0944f, 2.0944f)
                                     + seconds * 3.0f + index * 0.6f));
    case Pattern::Green: return green;
    case Pattern::Red: return red;
    case Pattern::Top: return edge == Top ? amber : glm::vec3(0);
    case Pattern::Bottom: return edge == Bottom ? amber : glm::vec3(0);
    case Pattern::Left: return edge == Left ? amber : glm::vec3(0);
    case Pattern::Right: return edge == Right ? amber : glm::vec3(0);
    default: return glm::vec3(0);
    }
}

// Logical indices run left to right and bottom to top. Wiring order only
// affects inspection patterns, so reversing a strip never reverses steering.
inline glm::vec3 ledPixel(const LedSettings &s, Cue cue, bool push, Edge edge, int i, float seconds)
{
    constexpr glm::vec3 off{0};
    const int count = s.count[edge];
    if (!s.enabled || cue.lost || !s.uses(edge))
        return off;
    if (s.pattern != Pattern::Guidance)
        return testPixel(s.pattern, edge, s.reversed[edge] ? count - 1 - i : i, seconds);
    const bool locked = cue.aligned();
    if (!cue.available || (locked && s.style == Concept::Dark))
        return off;

    const auto v = cue.signal(push);
    const float primary[] = {v.y, -v.y, -v.x, v.x};
    const float strength = primary[edge];
    const float mid = (count - 1) * 0.5f;
    const float distance = std::abs(i - mid);
    auto color = s.style == Concept::Mono ? (locked ? green : cyan) : errorColor(cue.error());
    auto intensity = [&](float error) {
        return s.style == Concept::Brightness ? 1.f - .75f * glm::clamp(error / 18.f, 0.f, 1.f) : 1.f;
    };

    if (s.layout == Layout::Solid) {
        if (!locked && strength < -1)
            return off;
        if (s.style == Concept::Mono)
            return color;
        return locked || strength <= 1 ? zoneColor(0) : intensity(strength) * glm::round(zoneColor(strength));
    }

    const bool cardinal = s.layout == Layout::Cardinal;
    const float axis = cardinal ? strength : (edge == Top || edge == Bottom ? v.x : v.y);
    if (locked || (!cardinal && std::abs(axis) <= 1.4f))
        return distance <= 1.05f ? green : off;
    if (cardinal && strength <= 1)
        return off;

    if (s.style == Concept::Marquee) {
        float phase = std::fmod(seconds * 7 - i * std::copysign(.4f, axis), float(count));
        if (phase < 0)
            phase += count;
        return phase < 2 || distance <= .5f ? color * .95f : off;
    }

    if (cardinal) {
        const float span = glm::min(mid, glm::max(.6f, strength / 14 * mid));
        return distance <= span ? color * intensity(cue.error()) : off;
    }
    // Use the prototype's double precision at inclusive LED boundaries.
    const double center = mid + glm::clamp(axis / 15.0, -1.0, 1.0) * mid;
    const double width = std::abs(axis) > 8 ? 1.8 : 1.1;
    return std::abs(i - center) <= width ? color * intensity(std::abs(axis)) : off;
}

} // namespace feedback
