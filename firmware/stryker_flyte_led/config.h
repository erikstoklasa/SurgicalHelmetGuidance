#pragma once

// ============================================================================
// STRYKER FLYTE SURGICAL HELMET - ESP32-WROOM-32 WS2812B HARDWARE CONFIG
// ============================================================================

// ----------------------------------------------------------------------------
// 1. WIRING TOPOLOGY & GPIO PINOUT (4 SEPARATE STRIPS + DAISY-CHAIN FALLBACK)
// ----------------------------------------------------------------------------
// Connect your 4 separate WS2812B strip DI (Data In) wires to these GPIO pins
// on your ESP32-WROOM-32:
//   - Top Brow Strip (13 LEDs)    -> GPIO 17
//   - Bottom Brow Strip (13 LEDs) -> GPIO 18
//   - Left Pillar Strip (6 LEDs)  -> GPIO 19
//   - Right Pillar Strip (6 LEDs) -> GPIO 21
//
// (GPIO 16 also outputs a combined daisy-chained signal simultaneously.)

#define LED_PIN_CHAIN  18   // Single-wire daisy-chain output (Left -> Bottom -> Right -> Top)

#define LED_PIN_TOP    17
#define LED_PIN_BOTTOM 16
#define LED_PIN_LEFT   19
#define LED_PIN_RIGHT  21

#define ENABLE_MULTI_PIN_OUTPUTS false

// ----------------------------------------------------------------------------
// 2. DEFAULT LED COUNTS PER VISOR SEGMENT
// ----------------------------------------------------------------------------
#define DEFAULT_NUM_TOP    13
#define DEFAULT_NUM_BOTTOM 13
#define DEFAULT_NUM_LEFT   6
#define DEFAULT_NUM_RIGHT  6

// Maximum LEDs supported per segment (pre-allocated buffer size)
#define MAX_LEDS_PER_STRIP 32
#define MAX_TOTAL_LEDS     (MAX_LEDS_PER_STRIP * 4)

// Default strip orientation reversal flags
//   - Top & Bottom strips: index 0 = Left (-X), index N-1 = Right (+X)
//   - Left & Right strips: index 0 = Top (+Y),  index N-1 = Bottom (-Y)
#define DEFAULT_REVERSE_TOP    false
#define DEFAULT_REVERSE_BOTTOM false
#define DEFAULT_REVERSE_LEFT   false
#define DEFAULT_REVERSE_RIGHT  true

// ----------------------------------------------------------------------------
// 3. POWER & BRIGHTNESS SAFETY (USB-C POWER PROTECTION)
// ----------------------------------------------------------------------------
#define DEFAULT_BRIGHTNESS 45
#define MAX_SAFE_MILLIAMPS 450

// ----------------------------------------------------------------------------
// 4. WI-FI & NETWORK CONFIGURATION
// ----------------------------------------------------------------------------
#define WIFI_STA_SSID     ""
#define WIFI_STA_PASSWORD ""

#define WIFI_AP_SSID      "Stryker-Flyte-Helmet"
#define WIFI_AP_PASSWORD  "surgical123"

#define MDNS_HOSTNAME     "stryker-helmet"
#define WS_PORT           81
#define SERIAL_BAUD_RATE  115200
#define RENDER_FPS        60
