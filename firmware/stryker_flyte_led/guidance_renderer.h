#pragma once

#include <Arduino.h>
#include <FastLED.h>
#include <math.h>
#include "config.h"

enum OperatingMode {
    MODE_GUIDANCE_STATE = 0, // ESP32 computes 60 FPS LED patterns from guidance vectors
    MODE_DIRECT_PIXELS  = 1, // Host streams raw RGB pixel arrays directly
    MODE_TEST_PATTERN   = 2  // Built-in hardware verification patterns ("identify", "rainbow", "off")
};

struct StripConfig {
    uint8_t numTop    = DEFAULT_NUM_TOP;
    uint8_t numBottom = DEFAULT_NUM_BOTTOM;
    uint8_t numLeft   = DEFAULT_NUM_LEFT;
    uint8_t numRight  = DEFAULT_NUM_RIGHT;

    bool revTop       = DEFAULT_REVERSE_TOP;
    bool revBottom    = DEFAULT_REVERSE_BOTTOM;
    bool revLeft      = DEFAULT_REVERSE_LEFT;
    bool revRight     = DEFAULT_REVERSE_RIGHT;

    uint8_t brightness = DEFAULT_BRIGHTNESS;
};

struct GuidanceState {
    // Head-centric visor steering vector (in degrees)
    float visorX        = 0.0f;
    float visorY        = 0.0f;
    float totalErrorDeg = 0.0f;
    bool  isLocked      = false;
    float lockThreshold = 2.0f;

    // Layout & Visual Cue identifiers (matching led_guidance.html)
    String layoutMode   = "cardinal_4";        // "cardinal_4" | "orthogonal_brow_sides" | "orthogonal_bottom_sides"
    String cueMode      = "option_1_standard"; // "option_1_standard" .. "option_5_moving_marquee"
    String testPattern  = "identify";          // "identify" | "rainbow" | "off"
};

class GuidanceRenderer {
public:
    // Logical strips (before orientation reversal)
    CRGB topStrip[MAX_LEDS_PER_STRIP];
    CRGB bottomStrip[MAX_LEDS_PER_STRIP];
    CRGB leftStrip[MAX_LEDS_PER_STRIP];
    CRGB rightStrip[MAX_LEDS_PER_STRIP];

    // Hardware output buffers for multi-pin wiring (after reversal)
    CRGB hwTop[MAX_LEDS_PER_STRIP];
    CRGB hwBottom[MAX_LEDS_PER_STRIP];
    CRGB hwLeft[MAX_LEDS_PER_STRIP];
    CRGB hwRight[MAX_LEDS_PER_STRIP];

    // Unified chain buffer for single-pin daisy-chained wiring
    CRGB chainBuffer[MAX_TOTAL_LEDS];

    StripConfig config;
    GuidanceState state;
    OperatingMode mode = MODE_GUIDANCE_STATE;

    void clearLogicalStrips() {
        fill_solid(topStrip, MAX_LEDS_PER_STRIP, CRGB::Black);
        fill_solid(bottomStrip, MAX_LEDS_PER_STRIP, CRGB::Black);
        fill_solid(leftStrip, MAX_LEDS_PER_STRIP, CRGB::Black);
        fill_solid(rightStrip, MAX_LEDS_PER_STRIP, CRGB::Black);
    }

    // Color palette matching led_guidance.html getErrorColor()
    CRGB getErrorBaseColor(float totalErrorDeg, bool isLocked) {
        if (state.cueMode == "option_2_monochrome") {
            return isLocked ? CRGB(0, 220, 20) : CRGB(56, 189, 248);
        }
        if (isLocked || totalErrorDeg <= state.lockThreshold) {
            return CRGB(0, 220, 20);    // Pure green (tuned for WS2812B)
        } else if (totalErrorDeg <= 5.5f) {
            return CRGB(56, 189, 248);  // Sky cyan (#38bdf8)
        } else if (totalErrorDeg <= 10.5f) {
            return CRGB(245, 158, 11);  // Amber (#f59e0b)
        } else {
            return CRGB(244, 63, 94);   // Rose red (#f43f5e)
        }
    }

    static CRGB scaleColorAlpha(CRGB color, float alpha) {
        alpha = constrain(alpha, 0.0f, 1.0f);
        CRGB out = color;
        out.nscale8_video((uint8_t)(alpha * 255.0f));
        return out;
    }

    // Matches drawDirectionalBarStrip() in led_guidance.html
    void renderDirectionalBarStrip(
        CRGB* strip,
        uint8_t n,
        float parallelVal,
        float primaryDirVal,
        float totalErrorDeg,
        bool isLocked,
        CRGB baseColor,
        float timeSec
    ) {
        if (n == 0) return;
        float mid = (n - 1) * 0.5f;
        bool sideActive = primaryDirVal > 1.0f;

        for (uint8_t i = 0; i < n; i++) {
            bool lit = false;
            float alpha = 1.0f;

            if (isLocked) {
                lit = fabsf((float)i - mid) <= 1.05f;
            } else if (sideActive) {
                if (state.cueMode == "option_5_moving_marquee") {
                    const float speed = 7.0f;
                    float phase = fmodf(timeSec * speed - (float)i * 0.4f, (float)n);
                    if (phase < 0.0f) phase += (float)n;
                    lit = (phase >= 0.0f && phase < 2.0f) || (fabsf((float)i - mid) <= 0.55f);
                    alpha = lit ? 0.95f : 0.15f;
                    // In marquee mode, keep a faint background glow on active side
                    if (!lit && sideActive) {
                        strip[i] = scaleColorAlpha(baseColor, 0.12f);
                        continue;
                    }
                } else {
                    float halfSpan = fminf(mid, fmaxf(0.6f, (primaryDirVal / 14.0f) * mid));
                    lit = fabsf((float)i - mid) <= halfSpan;
                }
            }

            if (lit && state.cueMode == "option_4_brightness" && !isLocked) {
                float normErr = constrain(totalErrorDeg / 18.0f, 0.0f, 1.0f);
                alpha = 0.20f + 0.80f * (1.0f - normErr);
            }

            strip[i] = lit ? scaleColorAlpha(baseColor, alpha) : CRGB::Black;
        }
    }

    // Smooth Red -> Yellow -> Green proximity color (no blue) for cardinal_4_solid
    static CRGB getSolidProximityColor(float errDeg, bool isLocked) {
        if (isLocked || errDeg <= 2.0f) {
            return CRGB(0, 220, 20);
        }
        if (errDeg <= 6.5f) {
            float t = constrain((errDeg - 2.0f) / 4.5f, 0.0f, 1.0f);
            return CRGB(
                (uint8_t)(0   + (250 - 0)   * t),
                (uint8_t)(220 + (204 - 220) * t),
                (uint8_t)(20  + (21  - 20)  * t)
            );
        }
        float t = constrain((errDeg - 6.5f) / 7.5f, 0.0f, 1.0f);
        return CRGB(
            (uint8_t)(250 + (244 - 250) * t),
            (uint8_t)(204 + (50  - 204) * t),
            (uint8_t)(21  + (50  - 21)  * t)
        );
    }

    // Static full-strip directional proximity mode ("cardinal_4_solid")
    void renderSolidDirectionalStrip(
        CRGB* strip,
        uint8_t n,
        float primaryDirVal,
        float totalErrorDeg,
        bool isLocked,
        CRGB baseColor
    ) {
        if (n == 0) return;
        bool axisAligned = fabsf(primaryDirVal) <= 1.0f;
        bool lit = isLocked || axisAligned || (primaryDirVal > 1.0f);
        float alpha = 1.0f;

        if (lit && state.cueMode == "option_4_brightness" && !isLocked && !axisAligned) {
            float normErr = constrain(primaryDirVal / 18.0f, 0.0f, 1.0f);
            alpha = 0.20f + 0.80f * (1.0f - normErr);
        }

        CRGB stripCol = (state.cueMode == "option_2_monochrome")
            ? baseColor
            : getSolidProximityColor(axisAligned ? 0.0f : primaryDirVal, isLocked || axisAligned);
        CRGB fillCol = lit ? scaleColorAlpha(stripCol, alpha) : CRGB::Black;
        for (uint8_t i = 0; i < n; i++) {
            strip[i] = fillCol;
        }
    }

    // Matches drawOrthogonalAxisBar() in led_guidance.html
    void renderOrthogonalAxisBar(
        CRGB* strip,
        uint8_t n,
        float signedAxisError,
        float absAxisError,
        bool isLocked,
        CRGB baseColor,
        float timeSec
    ) {
        if (n == 0) return;
        float mid = (n - 1) * 0.5f;
        bool axisLocked = (absAxisError <= 1.4f) || isLocked;
        CRGB axisColor = axisLocked ? CRGB(0, 220, 20) : baseColor;

        for (uint8_t i = 0; i < n; i++) {
            bool lit = false;
            float alpha = 1.0f;

            if (axisLocked) {
                lit = fabsf((float)i - mid) <= 1.05f;
            } else {
                if (state.cueMode == "option_5_moving_marquee") {
                    const float speed = 7.0f;
                    float dir = (signedAxisError > 0.0f) ? 1.0f : -1.0f;
                    float phase = fmodf(timeSec * speed - ((float)i * dir * 0.4f), (float)n);
                    if (phase < 0.0f) phase += (float)n;
                    lit = (phase >= 0.0f && phase < 2.0f) || (fabsf((float)i - mid) <= 0.55f);
                    alpha = lit ? 0.95f : 0.12f;
                    if (!lit) {
                        strip[i] = scaleColorAlpha(axisColor, 0.10f);
                        continue;
                    }
                } else {
                    float norm = constrain(signedAxisError / 15.0f, -1.0f, 1.0f);
                    float targetIdx = mid + norm * mid;
                    float width = (absAxisError > 8.0f) ? 1.8f : 1.1f;
                    lit = fabsf((float)i - targetIdx) <= width;
                }
            }

            if (lit && state.cueMode == "option_4_brightness" && !axisLocked) {
                float normErr = constrain(absAxisError / 18.0f, 0.0f, 1.0f);
                alpha = 0.20f + 0.80f * (1.0f - normErr);
            }

            strip[i] = lit ? scaleColorAlpha(axisColor, alpha) : CRGB::Black;
        }
    }

    // Render hardware verification patterns ("identify", "rainbow", "off")
    void renderTestPattern(uint32_t millisNow) {
        clearLogicalStrips();

        if (state.testPattern == "off") {
            return;
        }

        if (state.testPattern == "identify") {
            // Color-codes each strip and sets pixel 0 to pure White so the user
            // can immediately verify strip order and orientation on the helmet:
            //   TOP    = Cyan    (Pixel 0 = White -> should be Top-Left)
            //   BOTTOM = Magenta (Pixel 0 = White -> should be Bottom-Left)
            //   LEFT   = Amber   (Pixel 0 = White -> should be Top-of-Left)
            //   RIGHT  = Green   (Pixel 0 = White -> should be Top-of-Right)
            for (uint8_t i = 0; i < config.numTop; i++)
                topStrip[i] = (i == 0) ? CRGB::White : CRGB(0, 190, 255);
            for (uint8_t i = 0; i < config.numBottom; i++)
                bottomStrip[i] = (i == 0) ? CRGB::White : CRGB(230, 0, 200);
            for (uint8_t i = 0; i < config.numLeft; i++)
                leftStrip[i] = (i == 0) ? CRGB::White : CRGB(255, 160, 0);
            for (uint8_t i = 0; i < config.numRight; i++)
                rightStrip[i] = (i == 0) ? CRGB::White : CRGB(0, 230, 0);
            return;
        }

        if (state.testPattern == "rainbow") {
            uint8_t baseHue = (uint8_t)(millisNow / 15);
            fill_rainbow(topStrip, config.numTop, baseHue, 12);
            fill_rainbow(rightStrip, config.numRight, baseHue + 64, 12);
            fill_rainbow(bottomStrip, config.numBottom, baseHue + 128, 12);
            fill_rainbow(leftStrip, config.numLeft, baseHue + 192, 12);
            return;
        }
    }

    // Main 60Hz frame update
    void renderFrame(uint32_t millisNow) {
        if (mode == MODE_DIRECT_PIXELS) {
            // Logical strips are already populated by incoming "pixels" packet
            syncToHardwareBuffers();
            return;
        }

        if (mode == MODE_TEST_PATTERN) {
            renderTestPattern(millisNow);
            syncToHardwareBuffers();
            return;
        }

        // MODE_GUIDANCE_STATE
        clearLogicalStrips();

        float timeSec = millisNow / 1000.0f;
        bool isLocked = state.isLocked || (state.totalErrorDeg <= state.lockThreshold);

        // Option 3: Dark on Target -> all LEDs OFF when locked
        if (state.cueMode == "option_3_dark_on_target" && isLocked) {
            syncToHardwareBuffers();
            return;
        }

        CRGB baseColor = getErrorBaseColor(state.totalErrorDeg, isLocked);

        if (state.layoutMode == "cardinal_4") {
            renderDirectionalBarStrip(topStrip,    config.numTop,    state.visorX,  state.visorY, state.totalErrorDeg, isLocked, baseColor, timeSec);
            renderDirectionalBarStrip(bottomStrip, config.numBottom, state.visorX, -state.visorY, state.totalErrorDeg, isLocked, baseColor, timeSec);
            renderDirectionalBarStrip(leftStrip,   config.numLeft,   state.visorY, -state.visorX, state.totalErrorDeg, isLocked, baseColor, timeSec);
            renderDirectionalBarStrip(rightStrip,  config.numRight,  state.visorY,  state.visorX, state.totalErrorDeg, isLocked, baseColor, timeSec);
        } else if (state.layoutMode == "orthogonal_brow_sides") {
            renderOrthogonalAxisBar(topStrip,   config.numTop,   state.visorX, fabsf(state.visorX), isLocked, baseColor, timeSec);
            renderOrthogonalAxisBar(leftStrip,  config.numLeft, -state.visorY, fabsf(state.visorY), isLocked, baseColor, timeSec);
            renderOrthogonalAxisBar(rightStrip, config.numRight,-state.visorY, fabsf(state.visorY), isLocked, baseColor, timeSec);
        } else if (state.layoutMode == "orthogonal_bottom_sides") {
            renderOrthogonalAxisBar(bottomStrip, config.numBottom, state.visorX, fabsf(state.visorX), isLocked, baseColor, timeSec);
            renderOrthogonalAxisBar(leftStrip,   config.numLeft,  -state.visorY, fabsf(state.visorY), isLocked, baseColor, timeSec);
            renderOrthogonalAxisBar(rightStrip,  config.numRight, -state.visorY, fabsf(state.visorY), isLocked, baseColor, timeSec);
        } else if (state.layoutMode == "cardinal_4_solid") {
            renderSolidDirectionalStrip(topStrip,    config.numTop,     state.visorY, state.totalErrorDeg, isLocked, baseColor);
            renderSolidDirectionalStrip(bottomStrip, config.numBottom, -state.visorY, state.totalErrorDeg, isLocked, baseColor);
            renderSolidDirectionalStrip(leftStrip,   config.numLeft,   -state.visorX, state.totalErrorDeg, isLocked, baseColor);
            renderSolidDirectionalStrip(rightStrip,  config.numRight,   state.visorX, state.totalErrorDeg, isLocked, baseColor);
        }

        syncToHardwareBuffers();
    }

    // Apply strip reversal into hardware output buffers and chainBuffer
    void syncToHardwareBuffers() {
        fill_solid(hwTop, MAX_LEDS_PER_STRIP, CRGB::Black);
        fill_solid(hwBottom, MAX_LEDS_PER_STRIP, CRGB::Black);
        fill_solid(hwLeft, MAX_LEDS_PER_STRIP, CRGB::Black);
        fill_solid(hwRight, MAX_LEDS_PER_STRIP, CRGB::Black);

        for (uint8_t i = 0; i < config.numTop && i < MAX_LEDS_PER_STRIP; i++)
            hwTop[i] = config.revTop ? topStrip[config.numTop - 1 - i] : topStrip[i];
        for (uint8_t i = 0; i < config.numBottom && i < MAX_LEDS_PER_STRIP; i++)
            hwBottom[i] = config.revBottom ? bottomStrip[config.numBottom - 1 - i] : bottomStrip[i];
        for (uint8_t i = 0; i < config.numLeft && i < MAX_LEDS_PER_STRIP; i++)
            hwLeft[i] = config.revLeft ? leftStrip[config.numLeft - 1 - i] : leftStrip[i];
        for (uint8_t i = 0; i < config.numRight && i < MAX_LEDS_PER_STRIP; i++)
            hwRight[i] = config.revRight ? rightStrip[config.numRight - 1 - i] : rightStrip[i];

        // Populate chainBuffer in physical order: LEFT (6) -> BOTTOM (13) -> RIGHT (6) -> TOP (13)
        uint16_t offset = 0;
        for (uint8_t i = 0; i < config.numLeft && offset < MAX_TOTAL_LEDS; i++)
            chainBuffer[offset++] = hwLeft[i];
        for (uint8_t i = 0; i < config.numBottom && offset < MAX_TOTAL_LEDS; i++)
            chainBuffer[offset++] = hwBottom[i];
        for (uint8_t i = 0; i < config.numRight && offset < MAX_TOTAL_LEDS; i++)
            chainBuffer[offset++] = hwRight[i];
        for (uint8_t i = 0; i < config.numTop && offset < MAX_TOTAL_LEDS; i++)
            chainBuffer[offset++] = hwTop[i];
        while (offset < MAX_TOTAL_LEDS) {
            chainBuffer[offset++] = CRGB::Black;
        }
    }
};
