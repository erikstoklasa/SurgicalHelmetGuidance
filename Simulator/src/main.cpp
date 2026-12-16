
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <optional>
#include <cfloat>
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
#include "viewport.hpp"
#include "led_panel.hpp"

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
    const bool demoRecording = std::filesystem::equivalent(csvPath, demoPath, fileError);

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

    CSVPlayback playback(recordedFrames);

    int sourceMode = 0; // 0 = CSV, 1 = mock
    int previousSourceMode = 0;
    std::unordered_set<uint32_t> lostBodies;

    MovementTrails trails;
    bool showTrails = true;
    int trailLength = 120;

    std::optional<uint32_t> previousFrameNumber;

    Uint64 previousTicks = SDL_GetTicks();

    uint32_t selectedBodyId = 0;
    uint32_t renameEditingId = 0;
    char renameBuffer[128] = {};

    std::unordered_map<uint32_t, int> trackerRoles;

    const char *roleNames[] = {
        "Unassigned",
        "Head",
        "Drill",
        "Target"};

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

    TrackingDiagnostics diagnostics;

    ScenarioReference reference;

    bool showLedOverlay = demoRecording;
    int ledPattern = 0;
    bool automaticLedDemo = demoRecording;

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

        if (sourceMode != previousSourceMode)
        {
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

        auto findSceneId = [sourceMode, &csvToSceneId](uint32_t trackingId)
        {
            return sourceMode == 0 ? csvToSceneId.at(trackingId) : trackingId;
        };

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

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        static bool orbiting = false;
        static bool panning = false;

        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.WantCaptureMouse)
            orbiting = true;

        if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) && !io.WantCaptureMouse)
            panning = true;

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
            orbiting = false;

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle))
            panning = false;

        if (orbiting)
            viewport.orbit(io.MouseDelta.x, io.MouseDelta.y);

        if (panning)
            viewport.pan(io.MouseDelta.x, io.MouseDelta.y);

        if (!io.WantCaptureMouse && io.MouseWheel != 0.0f)
            viewport.zoom(io.MouseWheel);

        if (previousCamera)
        {
            float orbitDt = recordingVideo
                                ? 1.0f / VideoRecorder::FPS
                                : glm::clamp(
                                      static_cast<float>(dt),
                                      0.0f,
                                      0.05f);

            viewport.orbit(-8.0f * orbitDt, 0.0f);
        }

        // Render 3D background
        int fbWidth = 0;
        int fbHeight = 0;
        SDL_GetWindowSizeInPixels(window, &fbWidth, &fbHeight);

        if (fbWidth > 0 && fbHeight > 0)
        {
            viewport.render(
                scene,
                previousCamera ? 0 : selectedBodyId,
                fbWidth,
                fbHeight,
                previousCamera ? AxisDisplayMode::Hidden : static_cast<AxisDisplayMode>(axisMode),
                trails,
                showTrails && !previousCamera,
                trackerRoles,
                reference);

            ImGuiViewport *mainViewport = ImGui::GetMainViewport();
            ImVec2 pos = mainViewport->Pos;
            ImVec2 size = mainViewport->Size;

            ImGui::GetBackgroundDrawList(mainViewport)->AddImage(static_cast<ImTextureID>(viewport.texture()), pos, ImVec2(pos.x + size.x, pos.y + size.y), ImVec2(0, 1), ImVec2(1, 0));
        }
        if (showSceneManager)
        {
            // Scene Manager
            ImGui::SetNextWindowPos(
                ImVec2(28, 28), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(
                ImVec2(340, 540), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowBgAlpha(0.85f);

            ImGui::Begin("Scene Manager");
            ImGui::PushItemWidth(-ImGui::GetFontSize() * 10);

            const bool startPresentation = ImGui::Button("Start Presentation");
            ImGui::SameLine();
            const bool exportVideo = ImGui::Button("Save MP4");
            if (startPresentation || exportVideo)
            {
                sourceMode = 0;
                playback.time = 0.0;
                playback.playing = !exportVideo;
                playback.speed = 1.0f;
                previousCamera = viewport.cameraState();
                if (demoRecording)
                {
                    automaticLedDemo = true;
                    showLedOverlay = true;
                    viewport.setCamera({.distance = 5.0f, .target = {-0.08f, 0.56f, -0.07f}});
                }
                showSceneManager = false;
                videoStatus.clear();
                videoExportRequested = exportVideo;
            }

            if (!videoStatus.empty())
            {
                ImGui::TextWrapped(
                    "%s",
                    videoStatus.c_str());
            }

            ImGui::TextDisabled("F9 toggles controls");

            ImGui::Separator();

            if (demoRecording && ImGui::Button("Load Sample Scenario"))
            {
                sourceMode = 0;
                trackerRoles.clear();

                auto assignRole = [&](uint32_t trackingId, int role)
                {
                    auto it = csvToSceneId.find(trackingId);

                    if (it != csvToSceneId.end() &&
                        scene.findBody(it->second))
                    {
                        trackerRoles[it->second] = role;
                    }
                };

                assignRole(1, 1); // Head
                assignRole(2, 2); // Drill
                assignRole(3, 3); // Target

                reference.yawDeg = 180.0f;
                reference.elevationDeg = 0.0f;
                reference.depthMm = 50.0f;
                reference.visible = true;

                playback.time = 0.0;
                playback.playing = true;
            }
            ImGui::Separator();

            ImGui::BeginDisabled(sourceMode != 1);

            if (ImGui::Button("Add Body"))
                selectedBodyId = scene.addBody("New Body");

            ImGui::SameLine();

            ImGui::BeginDisabled(selectedBodyId == 0);

            if (ImGui::Button("Remove Selected"))
            {
                if (scene.removeBody(selectedBodyId))
                    selectedBodyId = 0;
            }
            ImGui::EndDisabled();

            ImGui::EndDisabled();
            ImGui::Separator();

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
            ImGui::Text("Manual Reference");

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

            ImGui::Separator();
            ImGui::Text("Camera");

            if (ImGui::Button("Reset Camera"))
                viewport.resetCamera();

            ImGui::Separator();

            ImGui::Combo(
                "Tracking Source",
                &sourceMode,
                "CSV Playback\0Mock Tracking\0");

            if (sourceMode == 0)
            {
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
            }

            ImGui::Text("Source: %s", sourceMode == 0 ? "CSV" : "MOCK");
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
                if (findSceneId(body.id) == selectedBodyId)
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
                ImGui::TextDisabled("No tracking data for selected body");
            }

            // Diagnostics
            ImGui::Separator();
            ImGui::Text("Diagnostics");

            ImGui::Text("Display FPS: %.1f", io.Framerate);

            ImGui::Text(
                "Tracking rate (estimated): %.1f Hz",
                diagnostics.getFrameRateHz());

            // Axis Display Mode
            ImGui::Separator();
            ImGui::Text("Visualization");

            ImGui::Combo(
                "Body Axes",
                &axisMode,
                "Always\0Selected only\0Hidden\0");

            // Movement Trails
            ImGui::Separator();
            ImGui::Text("Movement Trails");

            ImGui::Checkbox("Show Trails", &showTrails);

            ImGui::SliderInt(
                "Trail Length",
                &trailLength,
                10,
                500);

            if (ImGui::Button("Clear Trails"))
                trails.clear();

            ImGui::Separator();

            ImGui::Text("Helmet LED Simulation");

            ImGui::Checkbox("Show LEDs", &showLedOverlay);

            if (demoRecording)
                ImGui::Checkbox("Automatic LED Demo", &automaticLedDemo);

            // Manual controls remain available.
            // Disable them only while automatic CSV feedback is active.
            bool autoActive = automaticLedDemo && sourceMode == 0;

            ImGui::BeginDisabled(autoActive);

            ImGui::Combo(
                "LED Test Pattern",
                &ledPattern,
                "Off\0"
                "All Green\0"
                "Left Amber\0"
                "Right Amber\0"
                "Top Amber\0"
                "Bottom Amber\0"
                "All Red\0");

            ImGui::EndDisabled();

            if (autoActive)
            {
                ImGui::TextDisabled(
                    "Feedback synchronized with CSV playback");
            }

            ImGui::PopItemWidth();
            ImGui::End();
        }

        if (automaticLedDemo && sourceMode == 0)
        {

            struct DemoLedKeyframe
            {
                float time;
                float xError;
                float yError;
            };

            // Matches the Python drill animation.
            static constexpr DemoLedKeyframe cues[] = {
                {0.0f, -16.0f, 12.0f},
                {1.5f, -16.0f, 12.0f},
                {3.5f, -7.0f, 6.0f},
                {5.5f, -2.0f, 1.0f},
                {6.5f, 0.0f, 0.0f},
                {7.5f, 0.0f, 0.0f},
                {8.7f, 9.0f, -6.0f},
                {10.4f, 4.0f, -3.0f},
                {11.5f, 0.0f, 0.0f},
                {15.0f, 0.0f, 0.0f}};

            const float t = static_cast<float>(playback.time);

            float errorX = 0.0f;
            float errorY = 0.0f;

            constexpr int cueCount =
                sizeof(cues) / sizeof(cues[0]);

            for (int i = 0; i < cueCount - 1; ++i)
            {
                const auto &a = cues[i];
                const auto &b = cues[i + 1];

                if (t <= b.time)
                {
                    float u = (t - a.time) / (b.time - a.time);
                    u = glm::clamp(u, 0.0f, 1.0f);
                    u = u * u * (3.0f - 2.0f * u);

                    errorX =
                        a.xError + (b.xError - a.xError) * u;

                    errorY =
                        a.yError + (b.yError - a.yError) * u;

                    break;
                }
            }

            // The scripted correction values represent
            // world X and world Z directions.
            glm::vec3 worldCorrection(
                errorX,
                0.0f,
                errorY);

            glm::vec3 headCorrection = worldCorrection;

            // Convert the correction into the tracked Head's
            // coordinate system.
            for (const auto &body : scene.getBodies())
            {
                auto it = trackerRoles.find(body.id);

                if (!body.visible ||
                    it == trackerRoles.end() ||
                    it->second != 1)
                {
                    continue;
                }

                glm::quat headRotation(
                    body.rotation.w,
                    body.rotation.x,
                    body.rotation.y,
                    body.rotation.z);

                if (glm::dot(headRotation, headRotation) > 1e-8f)
                {
                    headRotation = glm::normalize(headRotation);

                    headCorrection =
                        glm::inverse(headRotation) * worldCorrection;
                }

                break;
            }

            // Helmet steering convention for the demonstration:
            // +X = correct toward wearer's right
            // -X = correct toward wearer's left
            // +Y = correct upward/forward
            // -Y = correct downward/backward

            const float visorX = -headCorrection.x;
            const float visorY = headCorrection.z;

            drawGuidanceLedOverlay(
                visorX,
                visorY,
                t,
                showLedOverlay);
        }
        else
        {
            // Existing manual LED patterns remain available.
            drawLedOverlay(ledPattern, showLedOverlay);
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

    viewport.shutdown();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    SDL_GL_DestroyContext(gl_context);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
