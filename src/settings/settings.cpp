#include "settings.h"
#include <Preferences.h>

AppSettings g_set;

namespace Settings {
static Preferences s_prefs;
static bool s_dirty = false;
static uint32_t s_dirtyMs = 0;

void load() {
  s_prefs.begin("radar", true);
  g_set.layer = s_prefs.getUChar("layer", g_set.layer) % LAYER_COUNT;
  g_set.defaultRange = s_prefs.getUChar("defRange", g_set.defaultRange) % RANGE_COUNT;
  g_set.theme = s_prefs.getUChar("theme", g_set.theme);
  g_set.facing = s_prefs.getUShort("facing", g_set.facing) % 360;
  g_set.distUnit = s_prefs.getUChar("uDist", g_set.distUnit) % 3;
  g_set.altUnit = s_prefs.getUChar("uAlt", g_set.altUnit) % 2;
  g_set.spdUnit = s_prefs.getUChar("uSpd", g_set.spdUnit) % 3;
  g_set.encReversed = s_prefs.getBool("encRev", g_set.encReversed);
  g_set.sweep = s_prefs.getUChar("sweep", g_set.sweep) % 3;
  g_set.groundVis = s_prefs.getUChar("gVis", g_set.groundVis) % 4;
  g_set.groundStyle = s_prefs.getUChar("gStyle", g_set.groundStyle) % 3;
  s_prefs.end();
  g_set.rangeIdx = g_set.defaultRange;
}

void saveNow() {
  s_prefs.begin("radar", false);
  s_prefs.putUChar("layer", g_set.layer);
  s_prefs.putUChar("defRange", g_set.defaultRange);
  s_prefs.putUChar("theme", g_set.theme);
  s_prefs.putUShort("facing", g_set.facing);
  s_prefs.putUChar("uDist", g_set.distUnit);
  s_prefs.putUChar("uAlt", g_set.altUnit);
  s_prefs.putUChar("uSpd", g_set.spdUnit);
  s_prefs.putBool("encRev", g_set.encReversed);
  s_prefs.putUChar("sweep", g_set.sweep);
  s_prefs.putUChar("gVis", g_set.groundVis);
  s_prefs.putUChar("gStyle", g_set.groundStyle);
  s_prefs.end();
  s_dirty = false;
  Serial.println("[set] saved");
}

void touch() { s_dirty = true; s_dirtyMs = millis(); }

void loop(uint32_t now) {
  if (s_dirty && now - s_dirtyMs >= SETTINGS_SAVE_DELAY_MS) saveNow();
}
}  // namespace Settings

namespace Units {
static String num(float v) {
  char b[16];
  if (v < 9.95f) snprintf(b, sizeof b, "%.1f", v);
  else snprintf(b, sizeof b, "%.0f", v);
  // "2.0" -> "2"
  size_t n = strlen(b);
  if (n > 2 && b[n - 1] == '0' && b[n - 2] == '.') b[n - 2] = 0;
  return String(b);
}

String dist(float nm) {
  switch (g_set.distUnit) {
    case DIST_MI: return num(nm * 1.150779f) + " mi";
    case DIST_KM: return num(nm * 1.852f) + " km";
    default: return num(nm) + " nm";
  }
}

String alt(int32_t ft) {
  long v = g_set.altUnit == ALT_M ? lroundf(ft * 0.3048f) : ft;
  char b[20];
  long a = labs(v);
  if (a >= 1000) snprintf(b, sizeof b, "%s%ld,%03ld", v < 0 ? "-" : "", a / 1000, a % 1000);
  else snprintf(b, sizeof b, "%ld", v);
  return String(b) + (g_set.altUnit == ALT_M ? " m" : " ft");
}

String speed(float kt) {
  char b[16];
  switch (g_set.spdUnit) {
    case SPD_MPH: snprintf(b, sizeof b, "%.0f mph", kt * 1.150779f); break;
    case SPD_KMH: snprintf(b, sizeof b, "%.0f km/h", kt * 1.852f); break;
    default: snprintf(b, sizeof b, "%.0f kt", kt);
  }
  return String(b);
}

const char* distName(uint8_t u) { static const char* n[] = {"nm", "mi", "km"}; return n[u % 3]; }
const char* altName(uint8_t u) { static const char* n[] = {"ft", "m"}; return n[u % 2]; }
const char* spdName(uint8_t u) { static const char* n[] = {"kt", "mph", "km/h"}; return n[u % 3]; }
}  // namespace Units
