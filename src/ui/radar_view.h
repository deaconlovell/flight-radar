#pragma once
#include "display/display.h"

struct Aircraft;

namespace RadarView {
void begin();                                     // allocate the static-layer cache
float rangeNm();
float pxPerNm();
// project a point given as distance/bearing from home; false if off the display
bool project(float distNm, float brgDeg, float& x, float& y);
bool projectLatLon(float lat, float lon, float& x, float& y);
bool isVisible(const Aircraft& a, uint32_t now);  // ground filter etc.

// Map outlines (+ airports) around home at the given scale and facing; for previews.
void drawMap(LGFX_Sprite& s, float pxPerNm, float facingDeg, bool airports, bool largeOnly = false);
// Full radar frame: cached base, sweep, aircraft and layers, status dot.
void draw(LGFX_Sprite& fb, uint32_t now, uint8_t layer);
// Flashing marker on the rim for emergencies (used on screens without the radar).
void drawEmergencyRim(LGFX_Sprite& fb, uint32_t now);
}  // namespace RadarView

namespace Status {
enum State : uint8_t { OK, STALE, ERROR, NO_WIFI, SIM };
State get();
}  // namespace Status
