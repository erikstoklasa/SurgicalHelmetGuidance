
#pragma once

#include <glad/gl.h>

#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <filesystem>
#include <string>
#include <vector>

class VideoRecorder
{
public:
    static constexpr int FPS = 30;

    bool start(int width, int height)
    {
        if (pipe_ || width <= 0 || height <= 0)
            return false;

        if (std::system(
                "command -v ffmpeg >/dev/null 2>&1") != 0)
        {
            std::fprintf(stderr, "FFmpeg is not installed\n");
            return false;
        }

        std::error_code error;
        std::filesystem::create_directories(
            "recordings", error);

        if (error)
            return false;

        width_ = width;
        height_ = height;

        pixels_.resize(
            static_cast<size_t>(width) *
            static_cast<size_t>(height) * 3);

        // Ignore broken-pipe signals if FFmpeg fails.
        std::signal(SIGPIPE, SIG_IGN);

        const std::string command =
            "ffmpeg -nostdin -hide_banner -loglevel error "
            "-y -f rawvideo -pixel_format rgb24 "
            "-video_size " +
            std::to_string(width) + "x" +
            std::to_string(height) +
            " -framerate " + std::to_string(FPS) +
            " -i pipe:0 "
            "-vf 'vflip,pad=ceil(iw/2)*2:ceil(ih/2)*2' "
            "-an -c:v libx264 -preset veryfast "
            "-crf 20 -pix_fmt yuv420p "
            "-movflags +faststart "
            "recordings/presentation_demo.mp4";

        pipe_ = ::popen(command.c_str(), "w");

        return pipe_ != nullptr;
    }

    bool captureFrame()
    {
        if (!pipe_)
            return false;

        // Capture the completed application window,
        // including ImGui and peripheral LEDs.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glReadBuffer(GL_BACK);

        GLint previousAlignment = 4;
        glGetIntegerv(
            GL_PACK_ALIGNMENT,
            &previousAlignment);

        glPixelStorei(GL_PACK_ALIGNMENT, 1);

        glReadPixels(
            0, 0,
            width_, height_,
            GL_RGB,
            GL_UNSIGNED_BYTE,
            pixels_.data());

        glPixelStorei(
            GL_PACK_ALIGNMENT,
            previousAlignment);

        const size_t written = std::fwrite(
            pixels_.data(),
            1,
            pixels_.size(),
            pipe_);

        return written == pixels_.size();
    }

    bool finish()
    {
        if (!pipe_)
            return false;

        const int result = ::pclose(pipe_);
        pipe_ = nullptr;

        return result == 0 &&
               std::filesystem::exists(
                   "recordings/presentation_demo.mp4");
    }

    ~VideoRecorder()
    {
        if (pipe_)
            finish();
    }

private:
    FILE *pipe_ = nullptr;

    int width_ = 0;
    int height_ = 0;

    std::vector<unsigned char> pixels_;
};
