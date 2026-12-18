#pragma once
#include <Arduino.h>
#include "config.h"

enum DistUnit : uint8_t { DIST_NM, DIST_MI, DIST_KM };
enum AltUnit : uint8_t { ALT_FT, ALT_M };
enum SpdUnit : uint8_t { SPD_KT, SPD_MPH, SPD_KMH };
enum SweepMode : uint8_t { SWEEP_THEME, SWEEP_ON, SWEEP_OFF };
enum GroundVis : uint8_t { GROUND_ALWAYS, GROUND_NEVER, GROUND_AUTO, GROUND_ALTERNATE };
enum GroundStyle : uint8_t { GSTYLE_FADED, GSTYLE_OUTLINE, GSTYLE_DOT };
enum PendingLoc : uint8_t { PEND_NONE, PEND_SEARCH, PEND_IP };

// Altitude filter steps (feet). ALT_MAX_FT 0 = no upper limit.
#define ALT_MIN_COUNT 6
#define ALT_MAX_COUNT 6
static constexpr int32_t ALT_MIN_FT[ALT_MIN_COUNT] = {0, 1000, 2000, 5000, 10000, 20000};
static constexpr int32_t ALT_MAX_FT[ALT_MAX_COUNT] = {2000, 5000, 10000, 20000, 30000, 0};

struct AppSettings {
  // persisted
  uint8_t layer = 0;
  uint8_t defaultRange = DEFAULT_RANGE_IDX;
  uint8_t theme = 0;
  bool autoNight = false;   // switch to nightTheme between sunset and sunrise
  uint8_t nightTheme = 1;   // "Night"
  uint16_t facing = 0;  // degrees, compass direction that is "up" on screen
  uint8_t distUnit = DIST_NM, altUnit = ALT_FT, spdUnit = SPD_KT;
  bool encReversed = ENC_REVERSED;
  uint8_t sweep = SWEEP_THEME;
  uint8_t groundVis = GROUND_AUTO, groundStyle = GSTYLE_FADED;
  // filters
  uint8_t altMin = 0;                 // index into ALT_MIN_FT
  uint8_t altMax = ALT_MAX_COUNT - 1; // index into ALT_MAX_FT (last = no limit)
  uint8_t catMask = 0x0F;             // bit per CatGroup
  bool emergOnly = false;
  uint8_t refreshSec = DEFAULT_REFRESH_S;
  bool setupDone = false;
  // home location
  bool hasHome = false;
  float homeLat = 0, homeLon = 0;
  char homeName[64] = "";
  // location typed in the setup portal, resolved once online
  uint8_t pendMode = PEND_NONE;
  char pendQuery[96] = "";
  // session only
  uint8_t rangeIdx = DEFAULT_RANGE_IDX;
};

extern AppSettings g_set;

namespace Settings {
void load();                 // from NVS
void touch();                // mark dirty; saved a few seconds later (flash wear)
void loop(uint32_t now);
void saveNow();

void setHome(float lat, float lon, const char* name);
uint32_t homeVersion();      // increments whenever the home location changes

String wifiSsid();
String wifiPass();
bool hasWifi();
void setWifi(const String& ssid, const String& pass);
void clearWifi();
void factoryReset();         // erase everything and restart
}  // namespace Settings

namespace Units {
String dist(float nm);       // "10 nm", "11.5 mi"
String alt(int32_t ft);      // "12,300 ft"
String speed(float kt);      // "450 kt"
const char* distName(uint8_t u);
const char* altName(uint8_t u);
const char* spdName(uint8_t u);
}  // namespace Units

// Lenient "41.8781, -87.6298" parser (also accepts spaces, N/S/E/W, degree signs).
bool parseCoords(const char* text, float& lat, float& lon);
