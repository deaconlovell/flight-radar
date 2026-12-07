#pragma once
#include <Arduino.h>
#include "config.h"

enum DistUnit : uint8_t { DIST_NM, DIST_MI, DIST_KM };
enum AltUnit : uint8_t { ALT_FT, ALT_M };
enum SpdUnit : uint8_t { SPD_KT, SPD_MPH, SPD_KMH };
enum SweepMode : uint8_t { SWEEP_THEME, SWEEP_ON, SWEEP_OFF };
enum GroundVis : uint8_t { GROUND_ALWAYS, GROUND_NEVER, GROUND_AUTO, GROUND_ALTERNATE };
enum GroundStyle : uint8_t { GSTYLE_FADED, GSTYLE_OUTLINE, GSTYLE_DOT };

struct AppSettings {
  // persisted
  uint8_t layer = 0;
  uint8_t defaultRange = DEFAULT_RANGE_IDX;
  uint8_t theme = 0;
  uint16_t facing = 0;  // degrees, compass direction that is "up" on screen
  uint8_t distUnit = DIST_NM, altUnit = ALT_FT, spdUnit = SPD_KT;
  bool encReversed = ENC_REVERSED;
  uint8_t sweep = SWEEP_THEME;
  uint8_t groundVis = GROUND_AUTO, groundStyle = GSTYLE_FADED;
  // session only
  uint8_t rangeIdx = DEFAULT_RANGE_IDX;
};

extern AppSettings g_set;

namespace Settings {
void load();                 // from NVS
void touch();                // mark dirty; saved a few seconds later (flash wear)
void loop(uint32_t now);
void saveNow();
}  // namespace Settings

namespace Units {
String dist(float nm);       // "10 nm", "11.5 mi"
String alt(int32_t ft);      // "12,300 ft"
String speed(float kt);      // "450 kt"
const char* distName(uint8_t u);
const char* altName(uint8_t u);
const char* spdName(uint8_t u);
}  // namespace Units
