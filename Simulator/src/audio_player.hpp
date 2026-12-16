#pragma once

#include <SDL3/SDL.h>
#include <optional>
#include <string>
#include "../core/audio_feedback.hpp"

class AudioPlayer {
public:
    feedback::Mode mode = feedback::Mode::Off;
    float volume = .25f;
    std::string error;

    bool previewing() const { return previewStart.has_value(); }
    feedback::Phase phase() const { return sequencer.phase; }

    void select(feedback::Mode next)
    {
        if (mode != next) {
            reset();
            mode = next;
        }
    }

    void reset()
    {
        if (stream)
            SDL_ClearAudioStream(stream);
        previewStart.reset();
        sequencer = {};
    }

    void togglePreview(double now)
    {
        const bool start = !previewing();
        reset();
        if (start)
            previewStart = now;
    }

    void update(double now, feedback::Cue cue, bool push, bool exporting)
    {
        using namespace feedback;
        if (mode == Mode::Off || exporting) {
            if (stream)
                close();
            if (!exporting)
                sequencer.next(now, mode, cue, push);
            return;
        }
        if (!stream && !open()) {
            fail();
            return;
        }
        if (previewStart) {
            const double elapsed = now - *previewStart;
            if (cue.lost || elapsed >= 4.2)
                reset();
            else
            {
                cue = previewCue(static_cast<float>(elapsed));
                push = false; // The preview always plays the same right/down sweep.
            }
        }

        const Phase previous = sequencer.phase;
        const Sound sound = sequencer.next(now, mode, cue, push);
        // A distance threshold can change in the middle of a pulse.
        // Clear stale audio only when interrupting or replacing a cue.
        if (phase() != previous && (phase() == Phase::Idle || sound.first.hz > 0))
            SDL_ClearAudioStream(stream);
        SDL_SetAudioStreamGain(stream, volume);
        if (sound.first.hz > 0) {
            const auto buffer = synthesize(sound);
            if (!SDL_PutAudioStreamData(stream, buffer.data(), int(buffer.size() * sizeof(float))) ||
                !SDL_FlushAudioStream(stream))
                fail();
        }
    }

    void close()
    {
        reset();
        if (stream)
            SDL_DestroyAudioStream(stream);
        stream = nullptr;
    }

private:
    SDL_AudioStream *stream = nullptr;
    std::optional<double> previewStart;
    feedback::Sequencer sequencer;

    bool open()
    {
        error.clear();
        if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO))
            return false;
        const SDL_AudioSpec format{SDL_AUDIO_F32, 2, feedback::sampleRate};
        stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, nullptr, nullptr);
        return stream && SDL_ResumeAudioStreamDevice(stream);
    }

    void fail()
    {
        error = SDL_GetError();
        close();
        mode = feedback::Mode::Off;
    }
};
