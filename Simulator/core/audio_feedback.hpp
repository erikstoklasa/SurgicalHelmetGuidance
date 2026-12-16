#pragma once

#include <vector>
#include <numbers>
#include "feedback.hpp"

namespace feedback {

enum class Mode { Off, Pulse, Pitch, Stereo };
enum class Wave { Sine, Triangle, Square };
enum class Phase { Idle, Far, Approaching, Aligned, Lost };

struct Tone {
    float hz = 0;
    float duration = 0;
    Wave wave = Wave::Sine;
    float gain = .5f;
    float pan = 0;
    float delay = 0;
};

struct Sound {
    Tone first, second;
    double interval = 0;
};

inline Cue previewCue(float elapsed)
{
    return {glm::vec2(12, -9) * glm::clamp(1 - elapsed / 3.3f, 0.f, 1.f), true};
}

inline Sound pulse(Mode mode, Cue cue, bool push, unsigned beat)
{
    if (mode == Mode::Off || !cue.available || cue.lost || cue.aligned())
        return {};
    const auto v = cue.signal(push);
    const float x = std::abs(v.x), y = std::abs(v.y);
    auto norm = [](float amount, float start, float end) {
        return glm::clamp((amount - start) / (end - start), 0.f, 1.f);
    };
    const float distance = norm(cue.error(), 2, 18);
    if (mode == Mode::Pulse)
        return {{660, .05f}, {}, .09 + .61 * distance};
    if (mode == Mode::Pitch) {
        const float hz = 900 * std::pow(1.f / 3, norm(x, 1, 15));
        return {{hz, .06f, Wave::Triangle, .55f}, {}, .09 + .51 * norm(y, 1, 15)};
    }
    const double interval = .11 + .45 * distance;
    if (x > 1 && (y <= 1 || beat % 2 == 0)) {
        const float pan = std::copysign(.55f + .4f * norm(x, 1, 8), v.x);
        return {{600, .06f, Wave::Triangle, .5f, pan}, {}, interval};
    }
    if (v.y > 0)
        return {{1050, .05f, Wave::Sine, .42f}, {}, interval};
    return {{330, .08f, Wave::Triangle, .6f}, {}, interval};
}

// Timings use a monotonic clock, independent of seeks and replay speed.
struct Sequencer {
    Phase phase = Phase::Idle;
    double last = -10;
    unsigned beat = 0;

    Sound next(double now, Mode mode, Cue cue, bool push)
    {
        const Phase before = phase;
        if (!cue.available && !cue.lost) {
            *this = {};
            return {};
        }
        if (cue.lost) {
            phase = Phase::Lost;
            if (mode == Mode::Off || (before == phase && now - last < 1.5))
                return {};
            last = now;
            return {{392, .14f, Wave::Square, .22f},
                    {262, .20f, Wave::Square, .22f, 0, .17f}};
        }
        // Hysteresis prevents another chime for small movements at the threshold.
        if (cue.error() <= (before == Phase::Aligned ? 2.5f : 2.f)) {
            phase = Phase::Aligned;
            if (mode == Mode::Off || before == phase)
                return {};
            return {{880, .09f, Wave::Sine, .45f},
                    {1320, .16f, Wave::Sine, .45f, 0, .1f}};
        }

        phase = cue.error() <= 10 ? Phase::Approaching : Phase::Far;
        if (mode == Mode::Off)
            return {};
        const auto sound = pulse(mode, cue, push, beat);
        if ((before == Phase::Far || before == Phase::Approaching) && now - last < sound.interval)
            return {};
        last = now;
        ++beat;
        return sound;
    }
};

inline constexpr int sampleRate = 48000;

inline std::vector<float> synthesize(Sound sound)
{
    std::vector<float> samples;
    for (const Tone &tone : {sound.first, sound.second}) {
        if (!tone.hz)
            continue;
        const int offset = std::lround(tone.delay * sampleRate);
        const int frames = std::lround(tone.duration * sampleRate);
        samples.resize(2 * (offset + frames));
        const float left = std::sqrt(.5f * (1 - tone.pan));
        const float right = std::sqrt(.5f * (1 + tone.pan));
        for (int i = 0; i < frames; ++i) {
            const float t = float(i) / sampleRate;
            const float sine = std::sin(2 * std::numbers::pi_v<float> * tone.hz * t);
            float wave = sine;
            if (tone.wave == Wave::Triangle)
                wave = 2 * std::asin(sine) / std::numbers::pi_v<float>;
            if (tone.wave == Wave::Square)
                wave = std::copysign(1.f, sine);
            constexpr float attack = .006f;
            const float envelope = t < attack ? t / attack :
                std::exp(-8 * (t - attack) / (tone.duration - attack));
            const float value = wave * tone.gain * envelope;
            samples[2 * (i + offset)] = value * left;
            samples[2 * (i + offset) + 1] = value * right;
        }
    }
    return samples;
}

} // namespace feedback
