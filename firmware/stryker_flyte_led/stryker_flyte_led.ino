/**
 * ============================================================================
 * STRYKER FLYTE PERIPHERAL LED SURGICAL GUIDANCE SYSTEM — ESP32 FIRMWARE
 * ============================================================================
 * Supports:
 *   1. USB-C Serial (115200 baud) — Direct from Browser (WebSerial) or Python
 *   2. Wi-Fi WebSocket Server (ws://stryker-helmet.local:81 or ws://192.168.4.1:81)
 *   3. Simultaneous 1-Pin Daisy-Chain (GPIO 16) & 4-Pin Parallel (GPIO 17,18,19,21)
 *   4. On-board 60 FPS Head-Centric Guidance Renderer + Direct RGB Pixel Override
 *
 * Required Libraries (Arduino IDE Library Manager or PlatformIO):
 *   - FastLED (by Daniel Garcia)
 *   - ArduinoJson (by Benoit Blanchon, v7.x or v6.x)
 *   - WebSockets (by Markus Sattler / Links2004)
 */

#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebSocketsServer.h>
#include <ArduinoJson.h>
#include <FastLED.h>

#include "config.h"
#include "guidance_renderer.h"

GuidanceRenderer renderer;
WebSocketsServer wsServer = WebSocketsServer(WS_PORT);

String serialLineBuffer = "";
uint32_t lastFrameMs = 0;
uint32_t frameCounter = 0;
uint32_t lastFpsCalcMs = 0;
uint16_t measuredFps = 0;

// Helper to parse an array of [r, g, b] triples into a CRGB buffer
void parsePixelArray(JsonArray arr, CRGB* targetStrip, uint8_t maxLen) {
    if (arr.isNull()) return;
    uint8_t idx = 0;
    for (JsonVariant v : arr) {
        if (idx >= maxLen) break;
        if (v.is<JsonArray>()) {
            JsonArray rgb = v.as<JsonArray>();
            targetStrip[idx] = CRGB(
                (uint8_t)(rgb[0] | 0),
                (uint8_t)(rgb[1] | 0),
                (uint8_t)(rgb[2] | 0)
            );
        }
        idx++;
    }
}

// Build status JSON string
String buildStatusJson() {
    JsonDocument doc;
    doc["status"] = "ok";
    doc["device"] = "Stryker Flyte LED Controller";
    doc["fps"] = measuredFps;
    doc["mode"] = (int)renderer.mode;
    doc["layout"] = renderer.state.layoutMode;
    doc["cue"] = renderer.state.cueMode;
    doc["brightness"] = renderer.config.brightness;

    JsonObject pins = doc["pins"].to<JsonObject>();
    pins["chain"] = LED_PIN_CHAIN;
    pins["top"] = LED_PIN_TOP;
    pins["bottom"] = LED_PIN_BOTTOM;
    pins["left"] = LED_PIN_LEFT;
    pins["right"] = LED_PIN_RIGHT;

    JsonObject counts = doc["counts"].to<JsonObject>();
    counts["top"] = renderer.config.numTop;
    counts["bottom"] = renderer.config.numBottom;
    counts["left"] = renderer.config.numLeft;
    counts["right"] = renderer.config.numRight;

    JsonObject net = doc["network"].to<JsonObject>();
    net["ap_ip"] = WiFi.softAPIP().toString();
    net["sta_ip"] = WiFi.localIP().toString();
    net["mdns"] = String(MDNS_HOSTNAME) + ".local";
    net["ws_port"] = WS_PORT;

    String out;
    serializeJson(doc, out);
    return out;
}

// Process incoming JSON command from either USB-C Serial or Wi-Fi WebSocket
void handleJsonCommand(const char* jsonStr, int8_t wsClientNum = -1) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, jsonStr);
    if (err) {
        return;
    }

    const char* cmd = doc["cmd"] | "state";

    // 1. High-level pre-computed visor guidance state
    if (strcmp(cmd, "state") == 0) {
        renderer.mode = MODE_GUIDANCE_STATE;
        renderer.state.visorX = doc["vx"] | renderer.state.visorX;
        renderer.state.visorY = doc["vy"] | renderer.state.visorY;
        renderer.state.totalErrorDeg = doc["err"] | hypotf(renderer.state.visorX, renderer.state.visorY);
        renderer.state.isLocked = doc["locked"] | (renderer.state.totalErrorDeg <= renderer.state.lockThreshold);

        if (doc["layout"].is<const char*>()) {
            renderer.state.layoutMode = doc["layout"].as<String>();
        }
        if (doc["cue"].is<const char*>()) {
            renderer.state.cueMode = doc["cue"].as<String>();
        }
    }
    // 2. Raw spatial angles (ESP32 computes head-centric transformation on-board)
    else if (strcmp(cmd, "angles") == 0) {
        renderer.mode = MODE_GUIDANCE_STATE;
        float eraserX = doc["eraserX"] | 0.0f;
        float eraserY = doc["eraserY"] | 0.0f;
        float targetX = doc["targetX"] | 0.0f;
        float targetY = doc["targetY"] | 0.0f;
        float headYaw = doc["headYaw"] | 0.0f;
        float headRoll = doc["headRoll"] | 0.0f;
        const char* metaphor = doc["metaphor"] | "pull";

        float rawPullX = targetX - eraserX;
        float rawPullY = targetY - eraserY;
        float totalErr = hypotf(rawPullX, rawPullY);

        float sign = (strcmp(metaphor, "push") == 0) ? -1.0f : 1.0f;
        float tableVecX = rawPullX * sign;
        float tableVecY = rawPullY * sign;

        float rotDeg = -headYaw - headRoll;
        float rad = rotDeg * (PI / 180.0f);
        float cosA = cosf(rad);
        float sinA = sinf(rad);

        renderer.state.visorX = tableVecX * cosA - tableVecY * sinA;
        renderer.state.visorY = tableVecX * sinA + tableVecY * cosA;
        renderer.state.totalErrorDeg = totalErr;
        renderer.state.isLocked = totalErr <= renderer.state.lockThreshold;

        if (doc["layout"].is<const char*>()) {
            renderer.state.layoutMode = doc["layout"].as<String>();
        }
        if (doc["cue"].is<const char*>()) {
            renderer.state.cueMode = doc["cue"].as<String>();
        }
    }
    // 3. Direct RGB pixel arrays per strip
    else if (strcmp(cmd, "pixels") == 0) {
        renderer.mode = MODE_DIRECT_PIXELS;
        renderer.clearLogicalStrips();
        if (doc["top"].is<JsonArray>())
            parsePixelArray(doc["top"].as<JsonArray>(), renderer.topStrip, MAX_LEDS_PER_STRIP);
        if (doc["bottom"].is<JsonArray>())
            parsePixelArray(doc["bottom"].as<JsonArray>(), renderer.bottomStrip, MAX_LEDS_PER_STRIP);
        if (doc["left"].is<JsonArray>())
            parsePixelArray(doc["left"].as<JsonArray>(), renderer.leftStrip, MAX_LEDS_PER_STRIP);
        if (doc["right"].is<JsonArray>())
            parsePixelArray(doc["right"].as<JsonArray>(), renderer.rightStrip, MAX_LEDS_PER_STRIP);
    }
    // 4. Hardware configuration update (strip LED counts, direction flip, brightness)
    else if (strcmp(cmd, "config") == 0) {
        if (doc["numTop"].is<int>())
            renderer.config.numTop = constrain((int)doc["numTop"], 1, MAX_LEDS_PER_STRIP);
        if (doc["numBottom"].is<int>())
            renderer.config.numBottom = constrain((int)doc["numBottom"], 1, MAX_LEDS_PER_STRIP);
        if (doc["numLeft"].is<int>())
            renderer.config.numLeft = constrain((int)doc["numLeft"], 1, MAX_LEDS_PER_STRIP);
        if (doc["numRight"].is<int>())
            renderer.config.numRight = constrain((int)doc["numRight"], 1, MAX_LEDS_PER_STRIP);

        if (doc["revTop"].is<bool>())    renderer.config.revTop = doc["revTop"];
        if (doc["revBottom"].is<bool>()) renderer.config.revBottom = doc["revBottom"];
        if (doc["revLeft"].is<bool>())   renderer.config.revLeft = doc["revLeft"];
        if (doc["revRight"].is<bool>())  renderer.config.revRight = doc["revRight"];

        if (doc["brightness"].is<int>()) {
            renderer.config.brightness = constrain((int)doc["brightness"], 5, 255);
            FastLED.setBrightness(renderer.config.brightness);
        }

        String resp = buildStatusJson();
        if (wsClientNum >= 0) {
            wsServer.sendTXT(wsClientNum, resp);
        } else {
            Serial.println(resp);
        }
    }
    // 5. Built-in test patterns ("identify", "rainbow", "off")
    else if (strcmp(cmd, "test") == 0) {
        renderer.mode = MODE_TEST_PATTERN;
        renderer.state.testPattern = doc["pattern"] | "identify";
    }
    // 6. Query status / ping
    else if (strcmp(cmd, "status") == 0) {
        String resp = buildStatusJson();
        if (wsClientNum >= 0) {
            wsServer.sendTXT(wsClientNum, resp);
        } else {
            Serial.println(resp);
        }
    }
}

// WebSocket event handler
void onWebSocketEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
    switch (type) {
        case WStype_CONNECTED: {
            String statusMsg = buildStatusJson();
            wsServer.sendTXT(num, statusMsg);
            break;
        }
        case WStype_TEXT: {
            handleJsonCommand((const char*)payload, (int8_t)num);
            break;
        }
        default:
            break;
    }
}

void setupWiFi() {
    WiFi.mode(WIFI_AP_STA);

    // Always start the helmet softAP hotspot for zero-config wireless access
    WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASSWORD);

    // Optionally join lab/router Wi-Fi if configured in config.h
    if (strlen(WIFI_STA_SSID) > 0) {
        WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASSWORD);
        uint32_t startAttempt = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - startAttempt) < 5000) {
            delay(100);
        }
    }

    if (MDNS.begin(MDNS_HOSTNAME)) {
        MDNS.addService("ws", "tcp", WS_PORT);
    }

    wsServer.begin();
    wsServer.onEvent(onWebSocketEvent);
}

void setup() {
    Serial.begin(SERIAL_BAUD_RATE);
    serialLineBuffer.reserve(1024);

    // Initialize FastLED outputs:
    // 1. Single-pin daisy-chained output on LED_PIN_CHAIN (GPIO 16)
    FastLED.addLeds<WS2812B, LED_PIN_CHAIN, GRB>(renderer.chainBuffer, MAX_TOTAL_LEDS)
        .setCorrection(TypicalLEDStrip);

#if ENABLE_MULTI_PIN_OUTPUTS
    // 2. Parallel per-strip outputs on GPIO 17, 18, 19, 21
    FastLED.addLeds<WS2812B, LED_PIN_TOP, GRB>(renderer.hwTop, MAX_LEDS_PER_STRIP)
        .setCorrection(TypicalLEDStrip);
    FastLED.addLeds<WS2812B, LED_PIN_BOTTOM, GRB>(renderer.hwBottom, MAX_LEDS_PER_STRIP)
        .setCorrection(TypicalLEDStrip);
    FastLED.addLeds<WS2812B, LED_PIN_LEFT, GRB>(renderer.hwLeft, MAX_LEDS_PER_STRIP)
        .setCorrection(TypicalLEDStrip);
    FastLED.addLeds<WS2812B, LED_PIN_RIGHT, GRB>(renderer.hwRight, MAX_LEDS_PER_STRIP)
        .setCorrection(TypicalLEDStrip);
#endif

    // Cap brightness & USB-C current draw
    FastLED.setBrightness(renderer.config.brightness);
    FastLED.setMaxPowerInVoltsAndMilliamps(5, MAX_SAFE_MILLIAMPS);
    FastLED.clear(true);

    // Boot-up brief "identify" flash (1.5 seconds) so the user knows LEDs have power
    renderer.mode = MODE_TEST_PATTERN;
    renderer.state.testPattern = "identify";
    renderer.renderFrame(millis());
    FastLED.show();

    setupWiFi();

    delay(800);
    // Switch to normal guidance mode locked at 0° waiting for telemetry
    renderer.mode = MODE_GUIDANCE_STATE;
    renderer.state.visorX = 0.0f;
    renderer.state.visorY = 0.0f;
    renderer.state.totalErrorDeg = 0.0f;
    renderer.state.isLocked = true;

    Serial.println(buildStatusJson());
}

void pollSerialInput() {
    while (Serial.available() > 0) {
        char c = (char)Serial.read();
        if (c == '\n' || c == '\r') {
            if (serialLineBuffer.length() > 0) {
                handleJsonCommand(serialLineBuffer.c_str(), -1);
                serialLineBuffer = "";
            }
        } else {
            if (serialLineBuffer.length() < 2048) {
                serialLineBuffer += c;
            } else {
                serialLineBuffer = ""; // Prevent buffer overflow on noise
            }
        }
    }
}

void loop() {
    pollSerialInput();
    wsServer.loop();

    uint32_t now = millis();
    uint32_t frameIntervalMs = 1000 / RENDER_FPS;
    if (now - lastFrameMs >= frameIntervalMs) {
        lastFrameMs = now;
        renderer.renderFrame(now);
        FastLED.show();

        frameCounter++;
        if (now - lastFpsCalcMs >= 1000) {
            measuredFps = frameCounter;
            frameCounter = 0;
            lastFpsCalcMs = now;
        }
    }
}
