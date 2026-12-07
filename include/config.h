#pragma once
// All hardware pins and tunables live here. No credentials or locations in this file.

#define FW_VERSION "0.1.0-stage1"

// ---------------- Display (GC9A01 240x240, SPI, no MISO, no backlight) ----------------
#define TFT_SCLK 4
#define TFT_MOSI 6
#define TFT_CS   7
#define TFT_DC   5
#define TFT_RST  10
#define TFT_SPI_FREQ 80000000   // drop to 40000000 if the image shows noise
#define TFT_INVERT   true       // GC9A01 modules usually need inversion
#define TFT_BGR      false      // set true if red and blue swatches are swapped

#define SCREEN_W 240
#define SCREEN_H 240
#define SCREEN_CX 120
#define SCREEN_CY 120
#define SAFE_RADIUS 95          // ~190 px safe circle under the glass dome

// ---------------- Rotary encoder (EC11, common to GND, internal pull-ups) ----------------
#define ENC_PIN_A  1
#define ENC_PIN_B  2
#define ENC_PIN_SW 8            // active low
#define ENC_STEPS_PER_DETENT 4  // quadrature transitions per click: 1, 2 or 4 (verify in stage 1)
#define ENC_REVERSED false
#define BTN_DEBOUNCE_MS 20
#define BTN_LONG_MS     700
#define BTN_RESET_MS    10000   // factory-reset fallback hold

// ---------------- Onboard RGB LED ----------------
#define LED_RGB_PIN 48          // WS2812 on SuperMini (to be verified)
#define LED_BRIGHTNESS 24       // 0..255, it is inside the case

// ---------------- Misc ----------------
#define SERIAL_BAUD 115200
#define STATUS_PRINT_MS 5000
