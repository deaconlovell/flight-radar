#pragma once
// All hardware pins and tunables live here. No credentials or locations in this file.

#define FW_VERSION "0.5.0-stage5"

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

// ---------------- Radar / UI ----------------
#define RANGE_COUNT 6
static constexpr float RANGES_NM[RANGE_COUNT] = {2, 5, 10, 25, 50, 100};
#define DEFAULT_RANGE_IDX 2     // 10 nm
#define RANGE_PX 86             // radius of the outer range ring in pixels
#define SWEEP_PERIOD_MS 4000
#define LAYER_COUNT 5
#define IDLE_TIMEOUT_MS 60000   // menus/settings return to radar
#define TOAST_MS 1500
#define EMERGENCY_FLASH_MS 250
#define SETTINGS_SAVE_DELAY_MS 3000

// ---------------- Aircraft ----------------
#define MAX_AIRCRAFT 80
#define TRAIL_POINTS 24
#define EASE_MS 1500            // glide time toward a fresh reported position
#define STALE_POS_S 60          // drop aircraft whose position is older than this
#define GROUND_AUTO_MAX_NM 10   // "Auto" ground visibility: only at ranges <= this

// ---------------- Simulator (stage 2 demo data) ----------------
#define SIM_ENABLED 0          // 1 = fake traffic instead of live data (demo / offline testing)
#define SIM_HOME_LAT 41.8781f   // demo centre only; the real home is set in setup (stage 3)
#define SIM_HOME_LON -87.6298f
#define SIM_AIRCRAFT 32
#define SIM_POLL_MS 9000

// ---------------- Network ----------------
#define HOSTNAME "flightradar"            // http://flightradar.local
#define AP_SSID "FlightRadar-Setup"       // open setup network
#define AP_IP_BYTES 192, 168, 73, 1       // uncommon subnet: must not clash with home routers (192.168.0/1/4.x)
#define USER_AGENT "FlightRadar-ESP32/" FW_VERSION " (desk flight radar gadget)"
// planespotters.net requires a contact URL or email in the User-Agent (owner approved this one)
#define PHOTO_CONTACT_URL "https://github.com/deaconlovell"
#define PHOTO_USER_AGENT "FlightRadar-ESP32/" FW_VERSION " (desk flight radar; +" PHOTO_CONTACT_URL ")"
#define WIFI_CONNECT_TIMEOUT_MS 20000     // a newly entered network must join within this
#define WIFI_LOST_PORTAL_MS 120000        // saved network missing this long -> reopen setup portal
#define WIFI_RETRY_MS 30000
#define WIFI_RESTART_AFTER_MS (30UL * 60 * 1000)  // self-restart if offline this long
#define PORTAL_LINGER_MS 120000           // keep the portal up after success so the phone sees it
#define DEFAULT_REFRESH_S 9
#define MIN_REFRESH_S 8
#define NTP_SERVER "pool.ntp.org"

// ---------------- Live aircraft data ----------------
// Primary airplanes.live, fallback adsb.lol (same ADSBExchange v2 format). Both ~1 req/s max.
#define FEED_MAX_RADIUS_NM 250
#define FEED_RANGE_DEBOUNCE_MS 1200   // refetch this long after the knob stops changing range
#define FEED_MIN_GAP_MS 2000          // never two requests closer than this
#define FEED_BLOCK_MS (60UL * 60 * 1000)  // source refused us (401/403): use the other one this long
#define FEED_BUSY_BLOCK_MS 60000      // source said "too many requests" (429)

// ---------------- Misc ----------------
#define SERIAL_BAUD 115200
#define STATUS_PRINT_MS 5000
