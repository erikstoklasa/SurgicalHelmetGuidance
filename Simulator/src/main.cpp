
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <optional>
#include <unordered_set>
#include <cmath>
#include <algorithm>

#include <SDL3/SDL.h>
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"

#include "../core/scene.hpp"
#include "../core/helmet_view.hpp"
#include "viewport.hpp"
#include "feedback_controls.hpp"
#include "scene_controls.hpp"

#include "../sources/mock_tracking.hpp"
#include "../sources/csv_tracking.hpp"
#include "../sources/csv_playback.hpp"
#include "../core/movement_trails.hpp"
#include "../core/tracking_diagnostics.hpp"
#include "../core/scenario_reference.hpp"
#include "video_recorder.hpp"

int main(int argc, char **argv)
{
    const std::string demoPath = SIM_DATA_DIR "/presentation_demo.csv";
    std::string csvPath = demoPath;
    unsigned frameLimit = 0;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (arg == "--help")
        {
            std::printf("Usage: %s [--csv PATH] [--frames N] [--help]\n"
                        "  --csv PATH   Open a recording (default: presentation demo)\n"
                        "  --frames N   Exit after N frames without saving UI settings\n"
                        "  --help       Show this help and exit\n", argv[0]);
            return 0;
        }
        if (arg == "--csv" && i + 1 < argc && !std::string_view(argv[i + 1]).starts_with("--"))
        {
            csvPath = argv[++i];
        }
        else if (arg == "--frames" && i + 1 < argc)
        {
            const std::string_view value = argv[++i];
            const auto end = value.data() + value.size();
            const auto [ptr, error] = std::from_chars(value.data(), end, frameLimit);
            if (error != std::errc{} || ptr != end || frameLimit == 0)
            {
                std::fprintf(stderr, "--frames requires a positive integer\n");
                return 1;
            }
        }
        else
        {
            std::fprintf(stderr, "Unknown or incomplete option '%s'. Try --help.\n", argv[i]);
            return 1;
        }
    }

    std::vector<TrackingFrame> recordedFrames;
    try
    {
        recordedFrames = loadTrackingCSV(csvPath);
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "Failed to load '%s': %s\n", csvPath.c_str(), error.what());
        return 1;
    }
    std::error_code fileError;
    const bool demoPathSelected = std::filesystem::equivalent(csvPath, demoPath, fileError);

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::fprintf(stderr, "SDL error: %s\n", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    SDL_Window *window = SDL_CreateWindow(
        "Surgical Helmet Simulator",
        1280, 720,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);

    if (!window)
    {
        std::fprintf(stderr, "Window error: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GLContext gl_context = SDL_GL_CreateContext(window);

    if (!gl_context)
    {
        std::fprintf(stderr, "OpenGL error: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_GL_MakeCurrent(window, gl_context);

    if (!gladLoadGL((GLADloadfunc)SDL_GL_GetProcAddress))
    {
        std::fprintf(stderr, "Failed to load OpenGL\n");
        SDL_GL_DestroyContext(gl_context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO &io = ImGui::GetIO();
    if (frameLimit)
        io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

    ImGui::StyleColorsDark();

    ImGui_ImplSDL3_InitForOpenGL(window, gl_context);
    ImGui_ImplOpenGL3_Init("#version 330");

    Scene scene;

    std::printf(
        "Loaded %zu frames with %zu bodies in the first frame\n",
        recordedFrames.size(),
        recordedFrames.front().rigidBodies.size());

    std::unordered_map<uint32_t, uint32_t> csvToSceneId;

    for (const auto &frame : recordedFrames)
    {
        for (const auto &tracked : frame.rigidBodies)
        {
            if (!csvToSceneId.contains(tracked.id))
            {
                uint32_t sceneId = scene.addBody(
                    "Tracker " + std::to_string(tracked.id));

                csvToSceneId[tracked.id] = sceneId;
            }
        }
    }

    const bool demoRecording = demoPathSelected && csvToSceneId.contains(1) &&
                               csvToSceneId.contains(2) && csvToSceneId.contains(3);
    CSVPlayback playback(recordedFrames);

    int sourceMode = 0; // 0 = CSV, 1 = mock
    int previousSourceMode = 0;
    int requestedSource = 0; // 2 = isolated interactive scene
    std::unordered_set<uint32_t> lostBodies;

    MovementTrails trails;
    bool showTrails = true;
    int trailLength = 120;

    std::optional<uint32_t> previousFrameNumber;

    Uint64 previousTicks = SDL_GetTicks();

    uint32_t selectedBodyId = 0;
    controls::BodyEditor bodyEditor;

    std::unordered_map<uint32_t, int> trackerRoles;

    Viewport viewport;

    if (!viewport.init())
    {
        std::fprintf(stderr, "Viewport initialization failed\n");
        viewport.shutdown();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    bool showSceneManager = true;
    bool followHead = false;
    // The demo records a horizontal gaze above the table.
    float replayTilt = demoRecording ? 40.f : 0.f;
    float mockTilt = 0.f;
    std::optional<Viewport::Camera> previousCamera;
    auto endPresentation = [&]()
    {
        if (previousCamera)
            viewport.setCamera(*previousCamera);
        previousCamera.reset();
        showSceneManager = true;
    };
    VideoRecorder videoRecorder;

    bool videoExportRequested = false;
    bool recordingVideo = false;

    int videoFrameIndex = 0;
    int videoTotalFrames = 0;

    std::string videoStatus;
    bool running = true;

    TrackingFrame latestFrame;
    int axisMode = 1;
    int practiceAxes = 2;

    TrackingDiagnostics diagnostics;

    ScenarioReference reference;

    feedback::LedSettings leds;
    bool push = false;
    bool scripted = demoRecording;
    AudioPlayer audio;
    Practice practice;
    PracticeScene practiceScene;
    controls::Drag drag{};
    std::optional<Viewport::Camera> beforePractice;
    const Viewport::Camera practiceCamera{.yaw = -2.36f, .pitch = .45f,
                                          .distance = 2.40f, .target = {0, .56f, .22f}};
    const Viewport::Camera demoCamera{.distance = 3.65f, .target = {-.08f, .55f, -.07f}};
    auto loadSample = [&]() {
        audio.reset();
        trackerRoles.clear();
        trackerRoles[csvToSceneId.at(1)] = 1; // Head
        trackerRoles[csvToSceneId.at(2)] = 2; // Drill
        trackerRoles[csvToSceneId.at(3)] = 3; // Target
        reference = {.yawDeg = 180.0f};
        playback.time = 0;
        playback.playing = true;
        scripted = true;
        viewport.setCamera(demoCamera);
    };
    if (demoRecording)
        loadSample();

    while (running)
    {
        SDL_Event event;

        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);

            if (event.type == SDL_EVENT_QUIT)
                running = false;

            if (event.type == SDL_EVENT_KEY_DOWN &&
                event.key.key == SDLK_F9 &&
                !event.key.repeat && !recordingVideo && !videoExportRequested)
            {
                if (showSceneManager)
                    showSceneManager = false;
                else
                    endPresentation();
            }

            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                event.window.windowID == SDL_GetWindowID(window))
                running = false;
        }

        if (!running)
            break;

        Uint64 now = SDL_GetTicks();
        double dt = (now - previousTicks) / 1000.0;
        previousTicks = now;

        if (videoExportRequested)
        {
            videoExportRequested = false;

            int captureWidth = 0;
            int captureHeight = 0;

            SDL_GetWindowSizeInPixels(
                window,
                &captureWidth,
                &captureHeight);

            videoTotalFrames = std::max(
                1,
                static_cast<int>(
                    std::ceil(
                        playback.duration() * VideoRecorder::FPS)));

            videoFrameIndex = 0;

            if (videoRecorder.start(
                    captureWidth,
                    captureHeight))
            {
                recordingVideo = true;
            }
            else
            {
                videoStatus = "Could not start MP4 export.";
                endPresentation();
            }
        }

        const bool interactive = requestedSource == 2;
        std::string_view selectTab;
        if (interactive != beforePractice.has_value())
        {
            audio.reset();
            if (interactive)
            {
                beforePractice = viewport.cameraState();
                viewport.setCamera(practiceCamera);
                selectTab = "Scenario";
            }
            else
            {
                viewport.setCamera(*beforePractice);
                beforePractice.reset();
                selectTab = "Scene";
            }
        }

        auto findSceneId = [&](uint32_t trackingId)
        {
            return sourceMode == 0 ? csvToSceneId.at(trackingId) : trackingId;
        };
        if (!interactive)
        {
            sourceMode = requestedSource;
            if (sourceMode != previousSourceMode)
            {
                audio.reset();
                diagnostics.reset();
                trails.clear();
                previousFrameNumber.reset();
                previousSourceMode = sourceMode;
                selectedBodyId = 0;

                if (sourceMode == 0)
                {
                    for (auto &[csvId, sceneId] : csvToSceneId)
                        if (!scene.findBody(sceneId))
                            sceneId = scene.addBody("Tracker " + std::to_string(csvId));
                }

                // Bodies added in mock mode belong only to that source.
                for (const auto &body : scene.getBodies())
                    scene.findBody(body.id)->visible = sourceMode == 1;
            }

            if (sourceMode == 0)
            {
                if (recordingVideo)
                    playback.time = static_cast<double>(videoFrameIndex) / VideoRecorder::FPS;
                else
                    playback.update(dt);

                latestFrame = *playback.currentFrame();
            }
            else
            {
                std::vector<uint32_t> ids;
                for (const auto &body : scene.getBodies())
                    ids.push_back(body.id);
                latestFrame = makeMockFrame(now / 1000.0, ids);
            }

            // Keep held poses out of the source frame, diagnostics and trails.
            diagnostics.update(latestFrame);
            lostBodies.clear();
            if (sourceMode == 0)
            {
                for (const auto &[id, sceneId] : csvToSceneId)
                {
                    RigidBody *body = scene.findBody(sceneId);
                    const auto *stats = diagnostics.get(id);
                    const auto *pose = playback.lastValidPose(id);
                    body->visible = pose != nullptr;
                    if (pose)
                    {
                        body->position = pose->position;
                        body->rotation = pose->rotation;
                    }
                    if (!stats || !stats->valid)
                        lostBodies.insert(sceneId);
                }
            }

            const auto current = latestFrame.frameNumber;
            if (previousFrameNumber &&
                (current < *previousFrameNumber || current - *previousFrameNumber > 15))
                trails.clear();

            for (const auto &tracked : latestFrame.rigidBodies)
            {
                if (!tracked.trackingValid)
                    continue;
                const auto sceneId = findSceneId(tracked.id);
                if (sourceMode == 1)
                {
                    RigidBody *body = scene.findBody(sceneId);
                    body->position = tracked.position;
                    body->rotation = tracked.rotation;
                }
                if (previousFrameNumber != current)
                    trails.add(sceneId, tracked.position, static_cast<size_t>(trailLength));
            }
            previousFrameNumber = current;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        const auto *screen = ImGui::GetMainViewport();
        const ImVec2 origin = screen->Pos;
        const ImVec2 size = screen->Size;
        const auto &activeScene = interactive ? practiceScene.scene : scene;
        const auto &roles = interactive ? practiceScene.roles : trackerRoles;
        float &tilt = interactive ? practice.tilt : sourceMode == 0 ? replayTilt : mockTilt;
        if (!previousCamera && !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper &&
            !ImGui::IsAnyItemActive())
        {
            if (ImGui::IsKeyPressed(ImGuiKey_H, false))
                followHead = !followHead;
            controls::shortcuts(audio, interactive ? &practice : nullptr);
        }

        if (showSceneManager)
        {
            ImGui::SetNextWindowPos({origin.x + 28, origin.y + 28}, ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize({glm::clamp(size.x - 56.f, 260.f, 412.f), 0});
            ImGui::SetNextWindowSizeConstraints({0, 0}, {size.x, glm::max(100.f, size.y - 56)});
            ImGui::SetNextWindowBgAlpha(.85f);
            const bool expanded = ImGui::Begin("Scene Manager###SimulatorPanel", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
            if (expanded)
            {
                ImGui::RadioButton("CSV replay", &requestedSource, 0);
                ImGui::SameLine();
                ImGui::RadioButton("Mock", &requestedSource, 1);
                ImGui::SameLine();
                ImGui::RadioButton("Interactive", &requestedSource, 2);
                if (ImGui::GetWindowWidth() >= 400)
                    ImGui::SameLine();
                ImGui::Checkbox("Follow head", &followHead);
                controls::hint("H toggles the helmet camera. F9 hides the controls.");
                if (followHead)
                {
                    ImGui::BeginDisabled(interactive && practice.lost);
                    ImGui::SetNextItemWidth(-116);
                    ImGui::SliderFloat("Camera tilt", &tilt, -90, 90, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
                    controls::hint("Positive angles look down.");
                    ImGui::EndDisabled();
                }
            }
            if (expanded && ImGui::BeginTabBar("Workspace", ImGuiTabBarFlags_FittingPolicyScroll))
            {
                if (controls::beginTab("Scene", selectTab))
                {
                    if (interactive)
                        controls::note("Use Scenario to move the head, drill and target.");
                    else
                    {
                        if (sourceMode == 0)
                        {
                            ImGui::SeparatorText("Playback");
                            ImGui::Checkbox("Playing", &playback.playing);

                            ImGui::SliderFloat(
                                "Speed", &playback.speed,
                                0.1f, 3.0f, "%.1fx");

                            float timeline = static_cast<float>(playback.time);

                            if (ImGui::SliderFloat(
                                    "Timeline", &timeline,
                                    0.0f, static_cast<float>(playback.duration()),
                                    "%.2f s"))
                            {
                                playback.time = timeline;
                            }

                            if (ImGui::Button("Restart"))
                                playback.time = 0.0;
                            if (demoRecording)
                            {
                                ImGui::SameLine();
                                if (ImGui::Button("Load Sample Scenario"))
                                    loadSample();
                            }
                        }
                        bodyEditor.draw(scene, selectedBodyId, trackerRoles, lostBodies, sourceMode == 1);
                        ImGui::Checkbox("Show Trails", &showTrails);
                        ImGui::SliderInt("Trail Length", &trailLength, 10, 500);
                        if (ImGui::Button("Clear Trails"))
                            trails.clear();
                    }
                    ImGui::Combo("Body Axes", interactive ? &practiceAxes : &axisMode, "Always\0Selected only\0Hidden\0");
                    controls::endTab();
                }
                if (controls::beginTab("Scenario", selectTab))
                {
                    if (interactive)
                    {
                        controls::practicePanel(practice, practiceScene.reference, drag, leds, followHead);
                        if (!leds.enabled || leds.pattern != feedback::Pattern::Guidance)
                        {
                            if (ImGui::Button("Resume LED guidance"))
                            {
                                leds.enabled = true;
                                leds.pattern = feedback::Pattern::Guidance;
                            }
                            ImGui::SameLine();
                            ImGui::TextDisabled("%s", leds.enabled ? "Test pattern active" : "LEDs off");
                        }
                    }
                    else
                    {
                        ImGui::SeparatorText("Reference");
                        controls::note("Angles are relative to the target. Depth extends inward from the entry point.");
                        ImGui::Checkbox("Show Reference", &reference.visible);

                        ImGui::SliderFloat(
                            "Yaw (deg)",
                            &reference.yawDeg,
                            -180.0f,
                            180.0f);

                        ImGui::SliderFloat(
                            "Elevation (deg)",
                            &reference.elevationDeg,
                            -89.0f,
                            89.0f);

                        ImGui::SliderFloat("Depth (mm)", &reference.depthMm, 1.0f, 200.0f,
                                           "%.1f mm", ImGuiSliderFlags_AlwaysClamp);

                        if (ImGui::Button("Reset Reference Direction"))
                        {
                            reference.yawDeg = 0.0f;
                            reference.elevationDeg = 0.0f;
                        }
                        if (demoRecording && sourceMode == 0)
                        {
                            ImGui::Separator();
                            ImGui::Checkbox("Scripted feedback", &scripted);
                            if (scripted)
                                controls::note("Cues follow the demo even when you edit the reference.");
                        }
                    }
                    controls::endTab();
                }
                if (controls::beginTab("LEDs", selectTab))
                {
                    controls::ledPanel(leds, push);
                    if (!interactive && !(demoRecording && sourceMode == 0 && scripted) &&
                        leds.pattern == feedback::Pattern::Guidance)
                        controls::note("Switch to Interactive to try live LED cues.");
                    controls::endTab();
                }
                if (controls::beginTab("Audio", selectTab))
                {
                    controls::audioPanel(audio, interactive ? &practice : nullptr, !lostBodies.empty());
                    controls::endTab();
                }
                if (controls::beginTab("Diagnostics", selectTab))
                {
                    ImGui::Text("Display FPS   %.1f", io.Framerate);
                    if (interactive)
                    {
                        ImGui::SeparatorText("Synthetic input");
                        if (practice.lost)
                            ImGui::TextDisabled("Tracking lost. Holding last pose.");
                        else
                        {
                            const auto movement = practice.cue().correction;
                            ImGui::Text("Handle tilt   %.1f, %.1f deg", practice.handle.x, practice.handle.y);
                            if (!practice.hideTarget)
                                ImGui::Text("Target tilt   %.1f, %.1f deg", practice.target.x, practice.target.y);
                            ImGui::Text("Yaw %.1f deg    Roll %.1f deg", practice.yaw, practice.roll);
                            ImGui::Text("Distance %.2f m    Height %.2f m", practice.headDistance, practice.headHeight);
                            ImGui::Text("Correction    %.1f right, %.1f forward (deg)", movement.x, movement.y);
                        }
                    }
                    else
                    {
                        controls::trackingPanel(scene, selectedBodyId, latestFrame, diagnostics, lostBodies,
                                                sourceMode == 0 ? &csvToSceneId : nullptr);
                    }
                    controls::endTab();
                }
                if (controls::beginTab("Presentation", selectTab))
                {
                    if (ImGui::Button("Reset Camera"))
                    {
                        followHead = false;
                        if (interactive)
                            viewport.setCamera(practiceCamera);
                        else if (demoRecording && sourceMode == 0)
                            viewport.setCamera(demoCamera);
                        else
                            viewport.resetCamera();
                    }
                    ImGui::SameLine();
                    ImGui::TextDisabled("H  Follow head    F9  Controls");
                    ImGui::Separator();
                    ImGui::BeginDisabled(interactive || sourceMode != 0);
                    const bool startPresentation = ImGui::Button("Start Presentation");
                    ImGui::SameLine();
                    const bool exportVideo = ImGui::Button("Save MP4");
                    controls::hint("Silent video. Replaces recordings/presentation_demo.mp4.");
                    ImGui::EndDisabled();
                    if (startPresentation || exportVideo)
                    {
                        playback.time = 0.0;
                        playback.playing = !exportVideo;
                        playback.speed = 1.0f;
                        previousCamera = viewport.cameraState();
                        if (demoRecording && !followHead)
                            viewport.setCamera({.distance = 5.0f, .target = {-0.08f, 0.56f, -0.07f}});
                        showSceneManager = false;
                        videoStatus.clear();
                        videoExportRequested = exportVideo;
                        audio.reset();
                    }
                    if (interactive || sourceMode != 0)
                        ImGui::TextDisabled("Select CSV replay to present or export.");
                    else
                        controls::note(followHead ? "Playback and MP4 use the helmet view."
                                                  : "The camera orbits the scene during playback and export.");
                    if (!videoStatus.empty())
                        ImGui::TextWrapped("%s", videoStatus.c_str());
                    controls::endTab();
                }
                ImGui::EndTabBar();
            }
            ImGui::End();
        }

        const bool useScript = !interactive && demoRecording && sourceMode == 0 && scripted;
        feedback::Cue cue;
        if (interactive)
        {
            practiceScene.update(practice);
            cue = practice.cue();
        }
        else if (!lostBodies.empty())
            cue.lost = true;
        else if (useScript)
        {
            // The bundled script was authored for the original head tracker.
            const auto &q = scene.findBody(csvToSceneId.at(1))->rotation;
            cue = feedback::scriptedCue(static_cast<float>(playback.time), {q.w, q.x, q.y, q.z});
        }
        audio.update(ImGui::GetTime(), cue, push, recordingVideo || videoExportRequested);

        // Practice already applies tilt to the synthetic head pose.
        const auto helmet = followHead ? helmetView(activeScene, roles, interactive ? 0.f : tilt) : std::nullopt;
        if (!helmet)
        {
            if (previousCamera)
            {
                const float orbitDt = recordingVideo ? 1.f / VideoRecorder::FPS
                                                     : glm::clamp(float(dt), 0.f, .05f);
                if (!followHead)
                    viewport.orbit(-8.f * orbitDt, 0);
            }
            else if (!io.WantCaptureMouse)
            {
                if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0))
                    viewport.orbit(io.MouseDelta.x, io.MouseDelta.y);
                if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0))
                    viewport.pan(io.MouseDelta.x, io.MouseDelta.y);
                if (io.MouseWheel != 0)
                    viewport.zoom(io.MouseWheel);
            }
        }

        int fbWidth = 0, fbHeight = 0;
        SDL_GetWindowSizeInPixels(window, &fbWidth, &fbHeight);
        if (fbWidth > 0 && fbHeight > 0 && size.x > 0 && size.y > 0)
        {
            viewport.render(
                activeScene,
                previousCamera || interactive ? 0 : selectedBodyId,
                fbWidth, fbHeight,
                previousCamera ? AxisDisplayMode::Hidden : static_cast<AxisDisplayMode>(interactive ? practiceAxes : axisMode),
                trails, showTrails && !interactive && !previousCamera,
                roles, interactive ? practiceScene.reference : reference,
                helmet ? &*helmet : nullptr);

            ImGui::GetBackgroundDrawList()->AddImage(static_cast<ImTextureID>(viewport.texture()),
                origin, {origin.x + size.x, origin.y + size.y}, {0, 1}, {1, 0});
            const float seconds = !interactive && sourceMode == 0 &&
                                  (leds.pattern == feedback::Pattern::Guidance || recordingVideo)
                                      ? float(playback.time) : float(ImGui::GetTime());
            if (interactive || useScript || leds.pattern != feedback::Pattern::Guidance)
                drawLedOverlay(leds, cue, push, seconds, origin, size);
            const char *cameraWarning = nullptr;
            if (followHead && !helmet)
            {
                const bool assigned = std::any_of(roles.begin(), roles.end(),
                    [](const auto &role) { return role.second == 1; });
                cameraWarning = assigned ? "No valid Head pose" : "Assign Head in Scene";
            }
            if (showSceneManager || cue.lost || cameraWarning)
                controls::status(origin, size, cue, useScript,
                                 leds.enabled && leds.pattern != feedback::Pattern::Guidance, cameraWarning);
        }

        // Render UI
        ImGui::Render();

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbWidth, fbHeight);
        glClearColor(0.10f, 0.11f, 0.14f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        if (recordingVideo)
        {
            const bool captured =
                videoRecorder.captureFrame();

            if (!captured)
            {
                videoRecorder.finish();

                recordingVideo = false;
                endPresentation();

                videoStatus = "MP4 export failed.";

                SDL_SetWindowTitle(
                    window,
                    "Surgical Helmet Simulator");
            }
            else
            {
                ++videoFrameIndex;

                if (videoFrameIndex >= videoTotalFrames)
                {
                    const bool saved =
                        videoRecorder.finish();

                    recordingVideo = false;
                    endPresentation();

                    playback.time = playback.duration();
                    playback.playing = false;

                    videoStatus = saved
                                      ? "Saved: recordings/presentation_demo.mp4"
                                      : "MP4 export failed.";

                    SDL_SetWindowTitle(
                        window,
                        "Surgical Helmet Simulator");
                }
                else
                {
                    const std::string title =
                        "Surgical Helmet Simulator - Exporting MP4 (" +
                        std::to_string(videoFrameIndex) + "/" +
                        std::to_string(videoTotalFrames) + ")";

                    SDL_SetWindowTitle(
                        window,
                        title.c_str());
                }
            }
        }

        SDL_GL_SwapWindow(window);
        if (frameLimit && --frameLimit == 0)
            running = false;
    }

    audio.close();
    viewport.shutdown();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    SDL_GL_DestroyContext(gl_context);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
