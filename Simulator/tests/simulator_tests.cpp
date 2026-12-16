#include "../core/scenario_reference.hpp"
#include "../core/tracking_diagnostics.hpp"
#include "../sources/csv_playback.hpp"
#include "../sources/csv_tracking.hpp"
#include <glm/gtc/quaternion.hpp>
#include <cstdlib>
#include <iostream>
#include <sstream>

constexpr auto header = "frame,time,id,x,y,z,qx,qy,qz,qw,mean_error,valid\n";

static void check(bool passed, const char* message)
{
    if (!passed)
    {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static void testPlayback()
{
    std::vector<TrackingFrame> frames(3);
    for (unsigned i = 0; i < frames.size(); ++i)
    {
        frames[i].frameNumber = i;
        frames[i].timestampSeconds = 10 + i * 0.5;
        TrackedRigidBody body;
        body.id = 42;
        body.position.x = static_cast<float>(i);
        frames[i].rigidBodies.push_back(body);
    }

    CSVPlayback playback(frames);
    playback.update(0.6);
    check(playback.currentFrame()->frameNumber == 1, "Use CSV timestamps");
    playback.playing = false;
    playback.update(2);
    check(playback.currentFrame()->frameNumber == 1, "Pause keeps the current frame");
    playback.time = 0;
    playback.playing = true;
    playback.speed = 2;
    playback.update(0.3);
    check(playback.currentFrame()->frameNumber == 1, "Double speed");
    playback.update(0.3);
    check(playback.currentFrame()->frameNumber == 0, "Loop playback");

    TrackingDiagnostics diagnostics;
    diagnostics.update(frames[0]);
    diagnostics.update(frames[1]);
    check(std::abs(diagnostics.get(42)->speedMps - 2) < 1e-5f, "Speed in metres per second");
    diagnostics.update(frames[1]);
    check(diagnostics.get(42)->speedHistory.size() == 2, "Pausing must not add speed samples");
    diagnostics.update(frames[0]);
    check(diagnostics.get(42)->speedMps == 0, "Seeking back resets speed");
}

static void testDropouts()
{
    std::istringstream csv(std::string(header) +
        "0,10,42,99,0,0,0,0,0,1,0,0\r\n"
        "1,11,42,1,0,0,0,0,0,1,0,1\r\n"
        "2,12,,,,,,,,,,\r\n"
        "3,13,42,99,0,0,0,0,0,1,0,0\r\n"
        "4,14,42,3,0,0,0,0,0,1,0,1\r\n");
    const auto frames = readTrackingCSV(csv);
    CSVPlayback playback(frames);
    TrackingDiagnostics diagnostics;
    check(!playback.lastValidPose(42), "Wait for a first valid pose");
    playback.time = 1;
    diagnostics.update(*playback.currentFrame());
    playback.time = 2;
    diagnostics.update(*playback.currentFrame());
    check(!diagnostics.get(42)->present && !diagnostics.get(42)->valid,
          "Held pose must not count as a measurement");
    check(playback.lastValidPose(42) == &frames[1].rigidBodies[0], "Hold missing pose");
    playback.time = 3;
    diagnostics.update(*playback.currentFrame());
    check(diagnostics.get(42)->present && !diagnostics.get(42)->valid, "Invalid sample");
    check(playback.lastValidPose(42) == &frames[1].rigidBodies[0], "Ignore invalid pose");
    playback.time = 4;
    diagnostics.update(*playback.currentFrame());
    check(playback.lastValidPose(42) == &frames[4].rigidBodies[0], "Recover tracking");
    check(diagnostics.get(42)->valid && diagnostics.get(42)->speedMps == 0,
          "Do not measure speed across a dropout");
    playback.time = 2.5;
    check(playback.lastValidPose(42) == &frames[1].rigidBodies[0], "Seek into a gap");
    playback.update(2);
    check(!playback.lastValidPose(42), "Never show a future pose after looping");
}

static void testInvalidCSV()
{
    for (const char* row : {"", "0,0,42", "0,0,42,abc,0,0,0,0,0,1,0,1",
                            "0,0,42,0,0,0,0,0,0,1,0,2"})
    {
        std::istringstream csv(std::string(header) + row);
        try {
            readTrackingCSV(csv);
            check(false, "Reject empty and malformed recordings");
        } catch (const std::runtime_error&) {}
    }
}

static void testReference()
{
    ScenarioReference reference;
    check(glm::length(reference.localDirection() - glm::vec3(0,0,1)) < 1e-5f, "Default direction");
    reference.yawDeg = 90;
    check(glm::length(reference.localDirection() - glm::vec3(1,0,0)) < 1e-5f, "Yaw");
    reference.elevationDeg = 90;
    check(glm::length(reference.localDirection() - glm::vec3(0,1,0)) < 1e-5f, "Elevation");

    reference.yawDeg = 180;
    reference.elevationDeg = 0;
    const auto target = glm::angleAxis(glm::radians(-90.0f), glm::vec3(1,0,0));
    const auto inward = target * reference.localDirection();
    const glm::vec3 entry(0.48f, 0.006f, 0.22f);
    const auto endpoint = reference.depthEndpoint(entry, inward);
    check(glm::length(endpoint - glm::vec3(0.48f, -0.044f, 0.22f)) < 1e-5f,
          "The demo's 50 mm depth points into the target");
    reference.depthMm = 80;
    check(glm::length(reference.depthEndpoint(entry, inward) - endpoint - glm::vec3(0,-0.030f,0)) < 1e-5f,
          "A further 30 mm moves the endpoint down");
}

int main()
{
    testPlayback();
    testDropouts();
    testInvalidCSV();
    testReference();
}
