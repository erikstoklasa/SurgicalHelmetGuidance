#include "../core/audio_feedback.hpp"
#include "../core/helmet_view.hpp"
#include "../core/led_feedback.hpp"
#include "../core/practice.hpp"

#include <cstdlib>
#include <iostream>

using namespace feedback;

static void check(bool passed, const char *message)
{
    if (!passed) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static bool near(double a, double b)
{
    return std::abs(a - b) < 1e-4;
}

static void testPractice()
{
    Practice p;
    p.handle = {0, 0};
    p.target = {3, 4};
    p.yaw = 60;
    p.roll = 30;
    auto cue = p.cue();
    check(near(cue.error(), 5) && near(cue.correction.x, 4) && near(cue.correction.y, -3),
          "Yaw and roll rotate the correction into the head frame");
    check(cue.signal(true) == -cue.signal(false), "Push reverses the cue");

    Practice preset;
    preset.snapAligned();
    check(preset.cue().aligned() && near(preset.cue().error(), .5), "Snap demonstrates the lock tolerance");
    for (float yaw : {90.f, -180.f, -90.f, 0.f}) {
        preset.quarterTurn();
        check(preset.yaw == yaw, "Quarter-turn preset wraps around the table");
    }

    PracticeScene view;
    auto rotation = [](const RigidBody *body) {
        auto q = body->rotation;
        return glm::quat(q.w, q.x, q.y, q.z);
    };
    for (glm::vec2 tilt : {glm::vec2(0), glm::vec2(3, 4), glm::vec2(-15, 15)}) {
        p.handle = p.target = tilt;
        view.update(p);
        auto *drill = view.scene.findBody(view.drill);
        auto *target = view.scene.findBody(view.target);
        auto d = rotation(drill) * glm::vec3(0, 0, 1);
        auto desired = rotation(target) * view.reference.localDirection();
        check(p.cue().aligned() && glm::distance(d, desired) < 1e-5f,
              "Aligned table angles give the same 3D drill and reference directions");
        auto tip = glm::vec3(drill->position.x, drill->position.y, drill->position.z) + d * (.353f * .8f);
        check(glm::distance(tip, glm::vec3(0, .006f, 0)) < 1e-5f, "Tilting leaves the tip fixed");
        check(view.reference.depthEndpoint(tip, desired).y < tip.y, "Planned depth goes inward");
    }
    p.hideTarget = true;
    view.update(p);
    check(!view.scene.findBody(view.target)->visible && p.cue().aligned(), "Hidden target keeps feedback");
    const auto held = view.scene.findBody(view.drill)->rotation;
    p.lost = true;
    p.handle = {0, 0};
    view.update(p);
    check(view.scene.findBody(view.drill)->rotation.x == held.x && p.cue().lost && !p.cue().available,
          "Loss holds the last pose and suppresses measurements");
    p.lost = false;
    for (int i = 0; i < 100; ++i) {
        p.randomize();
        check(p.cue().error() > 5.99f && p.cue().error() < 16.01f &&
              std::abs(p.handle.x) <= 17.5f && std::abs(p.handle.y) <= 17.5f,
              "Random error stays in range at a corner");
    }

    glm::quat identity{1, 0, 0, 0};
    check(scriptedCue(0, {0, 0, 0, 0}).lost, "An invalid head rotation cannot supply a cue");
    check(scriptedCue(0, identity).correction == glm::vec2(16, 12) &&
          scriptedCue(7, identity).aligned() && !scriptedCue(8.7f, identity).aligned() &&
          scriptedCue(15, identity).aligned(), "Script follows the original keyframes");
}

static void testHelmetView()
{
    Scene scene;
    const auto other = scene.addBody("Other");
    const auto id = scene.addBody("Wearer");
    auto *head = scene.findBody(id);
    std::unordered_map<uint32_t, int> roles{{other, 2}};
    check(!helmetView(scene, roles, 0), "No helmet view without an assigned Head");
    roles[id] = 1;
    head->visible = false;
    check(!helmetView(scene, roles, 0), "Wait for the first visible Head pose");
    head->visible = true;
    head->position = {2, 1, 0};
    auto camera = helmetView(scene, roles, 0);
    check(camera && camera->headId == id, "Camera uses the assigned scene body");
    const auto central = camera->view * glm::vec4(2, 1, 1, 1);
    check(near(central.x, 0) && near(central.y, 0) && near(central.z, -1),
          "Local +Z is the center of the wearer's view");
    camera = helmetView(scene, roles, 45);
    const auto below = camera->view * glm::vec4(2, 0, 1, 1);
    check(near(below.y, 0) && below.z < 0, "Positive tilt points down");

    head->position = {-1, 3, 5};
    const auto q = glm::angleAxis(glm::radians(80.f), glm::vec3(0, 1, 0)) *
                   glm::angleAxis(glm::radians(25.f), glm::vec3(0, 0, 1));
    head->rotation = {q.w, q.x, q.y, q.z};
    const auto view = helmetView(scene, roles, 0)->view;
    check(glm::length(glm::vec3(view * glm::vec4(-1, 3, 5, 1))) < 1e-5f,
          "Camera moves with the head");
    const auto up = view * glm::vec4(q * glm::vec3(0, 1, 0), 0);
    check(near(up.y, 1), "Head roll rotates the camera up vector");
    head->rotation = {0, 0, 0, 0};
    check(!helmetView(scene, roles, 0), "Ignore zero-length head rotations");
}

static void testMovingHead()
{
    Practice p;
    PracticeScene scene;
    LedSettings leds;
    p.handle = {0, 0};
    p.target = {10, 0};
    const Edge expected[] = {Right, Bottom, Left, Top};
    for (int turn = 0; turn < 4; ++turn) {
        p.yaw = turn * 90.f;
        p.roll = 0;
        const auto lit = [&](Edge edge) {
            return ledPixel(leds, p.cue(), false, edge, leds.count[edge] / 2, 0) != glm::vec3(0);
        };
        for (auto edge : {Top, Bottom, Left, Right})
            check(lit(edge) == (expected[turn] == edge), "Yaw selects the wearer's edge");

        for (float distance : {.6f, .77f, 1.5f}) {
            p.headDistance = distance;
            for (float roll : {-30.f, 30.f}) {
                p.roll = roll;
                scene.update(p);
                const auto &pos = scene.scene.findBody(scene.head)->position;
                check(near(std::hypot(pos.x, pos.z), distance) && near(pos.y, .87),
                      "Distance moves the head along its radius at constant height");
                const auto camera = helmetView(scene.scene, scene.roles, 0);
                check(camera.has_value(), "Interactive head has a view");
                // Compare positions at the same distance from the pivot so that
                // the length of the reference arrow does not influence direction.
                auto project = [&](glm::vec2 angles) {
                    const auto handle = glm::vec3(0, .006f, 0) - .2824f * Practice::inward(angles);
                    const auto v = camera->view * glm::vec4(handle, 1);
                    return glm::vec2(v) / -v.z;
                };
                const auto shift = project(p.target) - project(p.handle);
                check(lit(Right) == (shift.x > 0) && lit(Left) == (shift.x < 0) &&
                      lit(Top) == (shift.y > 0) && lit(Bottom) == (shift.y < 0),
                      "LED directions agree with the rolled helmet view");
                check(near(p.cue().error(), 10), "Moving the head preserves alignment error");
            }
        }
    }

    for (float threshold : {2.f, 5.5f, 10.5f}) {
        p.target = {threshold, 0};
        for (int a = -180; a < 180; ++a) {
            p.yaw = float(a);
            check(p.cue().error() == threshold, "Rotation must not flicker across color thresholds");
        }
    }
}

static void testHeadHeight()
{
    Practice p;
    PracticeScene scene;
    check(near(p.headHeight, .87), "Default head height is unchanged");
    p.yaw = 57;
    p.roll = -22;
    const auto correction = p.cue().correction;
    for (float distance : {.6f, .77f, 1.5f}) {
        p.headDistance = distance;
        scene.update(p);
        const auto start = scene.scene.findBody(scene.head)->position;
        const auto drill = scene.scene.findBody(scene.drill)->position;
        for (float height : {.45f, .87f, 1.5f}) {
            p.headHeight = height;
            const float tilt = p.tilt;
            scene.update(p);
            const auto eye = scene.scene.findBody(scene.head)->position;
            check(near(eye.y, height) && near(eye.x, start.x) && near(eye.z, start.z) && p.tilt == tilt,
                  "Height only moves the head vertically");
            p.aimAtDrill();
            scene.update(p);
            const auto camera = helmetView(scene.scene, scene.roles, 0);
            check(camera.has_value(), "Helmet camera remains available");
            const auto focus = camera->view * glm::vec4(0, .22f, 0, 1);
            check(near(focus.x, 0) && near(focus.y, 0) && focus.z < 0, "Aim centers the work area");
            const auto current = scene.scene.findBody(scene.drill)->position;
            check(current.x == drill.x && current.y == drill.y && current.z == drill.z &&
                  p.cue().correction == correction, "Repositioning leaves the drill and cue unchanged");
        }
    }
    p.lost = true;
    p.headHeight = .45f;
    scene.update(p);
    check(near(scene.scene.findBody(scene.head)->position.y, 1.5), "Hold height on tracking loss");
    p.lost = false;
    scene.update(p);
    check(near(scene.scene.findBody(scene.head)->position.y, .45), "Restore height after tracking resumes");
}

static void testLeds()
{
    LedSettings s;
    Cue cue{{12, -9}, true};
    constexpr glm::vec3 off{0};
    auto pixel = [&](Edge edge, int i) { return ledPixel(s, cue, false, edge, i, 0); };
    check(s.count == std::array{11, 11, 7, 7}, "Default strip lengths");
    check(pixel(Top, 5) == off && pixel(Bottom, 5) == red &&
          pixel(Left, 3) == off && pixel(Right, 3) == red, "Cardinal directions");
    check(ledPixel(s, cue, true, Left, 3, 0) == red, "Push lights opposite side");
    s.style = Concept::Mono;
    check(pixel(Right, 3) == cyan, "Monochrome outside lock");
    s.style = Concept::Brightness;
    auto far = pixel(Right, 3);
    cue.correction = {11, 0};
    check(pixel(Right, 3).r > far.r, "Brighter on approach");
    s.style = Concept::Marquee;
    check(pixel(Right, 1) != ledPixel(s, cue, false, Right, 1, .2f), "Marquee changes over time");
    s.style = Concept::Standard;
    s.layout = Layout::Brow;
    cue.correction = {12, -9};
    check(pixel(Top, 9) == red && pixel(Bottom, 9) == off &&
          pixel(Left, 3) == red && pixel(Right, 3) == red && pixel(Right, 4) == off,
          "Brow and sides include the pixel at the exact bar boundary");
    s.layout = Layout::Bottom;
    check(pixel(Bottom, 9) == red && pixel(Top, 9) == off, "Bottom strip replaces brow");
    s.layout = Layout::Solid;
    cue.correction = {15, 0};
    check(pixel(Left, 1) == off && pixel(Right, 0) == pixel(Right, 6) &&
          pixel(Top, 1) == zoneColor(0), "Solid zones color each axis separately");

    for (Layout layout : {Layout::Cardinal, Layout::Brow, Layout::Bottom, Layout::Solid}) {
        s.layout = layout;
        s.count = {1, 32, 4, 7};
        for (auto edge : {Top, Bottom, Left, Right}) {
            if (!s.uses(edge))
                continue;
            const int mid = s.count[edge] / 2;
            cue = {{0, 2}, true};
            s.style = Concept::Standard;
            check(pixel(edge, mid).g > 150, "Green at the two degree threshold");
            s.style = Concept::Dark;
            check(pixel(edge, mid) == off, "Dark on target");
            cue = {};
            check(pixel(edge, mid) == off, "No synthetic cues for unscripted sources");
        }
    }

    s.pattern = Pattern::Identify;
    check(pixel(Right, 6) == glm::vec3(255) && pixel(Right, 0) == green, "Identify reversed strip");
    cue.lost = true;
    check(pixel(Right, 6) == off, "Loss overrides test patterns");
    cue.lost = false;
    s.enabled = false;
    check(pixel(Right, 6) == off, "LED toggle overrides test patterns");
}

static void testAudio()
{
    const Cue diagonal{{12, -9}, true};
    check(near(pulse(Mode::Pulse, {{18, 0}, true}, false, 0).interval, .7) &&
          near(pulse(Mode::Pulse, {{3, 0}, true}, false, 0).first.hz, 660), "Pulse timing and pitch");
    const auto horizontal = pulse(Mode::Pitch, {{15, 0}, true}, false, 0);
    const auto vertical = pulse(Mode::Pitch, {{0, 15}, true}, false, 0);
    check(near(horizontal.first.hz, 300) && near(horizontal.interval, .09) &&
          near(vertical.first.hz, 900) && near(vertical.interval, .6), "Independent pitch and timing");
    const auto right = pulse(Mode::Stereo, diagonal, false, 0);
    check(right.first.pan > .9f && pulse(Mode::Stereo, diagonal, true, 0).first.pan < -.9f,
          "Stereo panning follows the metaphor");
    check(pulse(Mode::Stereo, diagonal, false, 1).first.hz == 330 &&
          pulse(Mode::Stereo, {{0, 8}, true}, false, 0).first.hz == 1050,
          "Alternating stereo cues skip completed axes");
    auto samples = synthesize(right);
    double leftEnergy = 0, rightEnergy = 0;
    for (size_t i = 0; i < samples.size(); i += 2) {
        leftEnergy += samples[i] * samples[i];
        rightEnergy += samples[i+1] * samples[i+1];
    }
    check(samples.size() == 5760 && rightEnergy > 10 * leftEnergy && leftEnergy > 0,
          "Rendered 60 ms tone favors the right channel");
    Sequencer seq;
    auto play = [&](double time, Cue cue) { return seq.next(time, Mode::Pulse, cue, false); };
    check(play(0, previewCue(0)).first.hz == 660 && play(.01, diagonal).first.hz == 0,
          "Preview starts with one pulse");
    const auto chime = play(3.3, previewCue(3.3f));
    check(chime.first.hz == 880 && chime.second.hz == 1320 && synthesize(chime).size() == 24960,
          "Alignment plays one rising pair");
    check(play(4, {{2.4f, 0}, true}).first.hz == 0 && play(4.1, {{2.6f, 0}, true}).first.hz == 660,
          "Alignment hysteresis");
    Cue lost{.lost = true};
    check(play(4.11, lost).second.hz == 262 && play(5.5, lost).first.hz == 0 &&
          play(5.62, lost).first.hz == 392, "Loss overrides pulses and repeats after 1.5 seconds");
    check(play(5.63, diagonal).first.hz == 660 && !play(6, {}).first.hz &&
          !seq.next(7, Mode::Off, lost, false).first.hz, "Resume immediately, idle and off stay silent");
    check(seq.phase == Phase::Lost && !seq.next(8, Mode::Off, diagonal, false).first.hz &&
          seq.phase == Phase::Far && !seq.next(9, Mode::Off, {{6, 0}, true}, false).first.hz &&
          seq.phase == Phase::Approaching && !seq.next(10, Mode::Off, {{1, 0}, true}, false).first.hz &&
          seq.phase == Phase::Aligned, "The visual phase indicator works while audio is muted");
}

int main()
{
    testPractice();
    testHelmetView();
    testMovingHead();
    testHeadHeight();
    testLeds();
    testAudio();
}
