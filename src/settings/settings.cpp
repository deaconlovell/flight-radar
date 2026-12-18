#include "settings.h"
#include <Preferences.h>
#include <nvs_flash.h>
#include <WiFi.h>

AppSettings g_set;

namespace Settings {
static Preferences s_prefs;
static bool s_dirty = false;
static uint32_t s_dirtyMs = 0;
static uint32_t s_homeVer = 0;

void load() {
  s_prefs.begin("radar", false);  // read-write: creates the namespace on a fresh device
  g_set.layer = s_prefs.getUChar("layer", g_set.layer) % LAYER_COUNT;
  g_set.defaultRange = s_prefs.getUChar("defRange", g_set.defaultRange) % RANGE_COUNT;
  g_set.theme = s_prefs.getUChar("theme", g_set.theme);
  g_set.autoNight = s_prefs.getBool("autoNight", g_set.autoNight);
  g_set.nightTheme = s_prefs.getUChar("nightTh", g_set.nightTheme);
  g_set.facing = s_prefs.getUShort("facing", g_set.facing) % 360;
  g_set.distUnit = s_prefs.getUChar("uDist", g_set.distUnit) % 3;
  g_set.altUnit = s_prefs.getUChar("uAlt", g_set.altUnit) % 2;
  g_set.spdUnit = s_prefs.getUChar("uSpd", g_set.spdUnit) % 3;
  g_set.encReversed = s_prefs.getBool("encRev", g_set.encReversed);
  g_set.sweep = s_prefs.getUChar("sweep", g_set.sweep) % 3;
  g_set.groundVis = s_prefs.getUChar("gVis", g_set.groundVis) % 4;
  g_set.groundStyle = s_prefs.getUChar("gStyle", g_set.groundStyle) % 3;
  g_set.altMin = s_prefs.getUChar("altMin", g_set.altMin) % ALT_MIN_COUNT;
  g_set.altMax = s_prefs.getUChar("altMax", g_set.altMax) % ALT_MAX_COUNT;
  g_set.catMask = s_prefs.getUChar("catMask", g_set.catMask) & 0x0F;
  g_set.emergOnly = s_prefs.getBool("emergOnly", g_set.emergOnly);
  g_set.refreshSec = constrain(s_prefs.getUChar("refresh", g_set.refreshSec), MIN_REFRESH_S, 60);
  g_set.setupDone = s_prefs.getBool("setupDone", false);
  g_set.hasHome = s_prefs.getBool("hasHome", false);
  g_set.homeLat = s_prefs.getFloat("homeLat", 0);
  g_set.homeLon = s_prefs.getFloat("homeLon", 0);
  s_prefs.getString("homeName", g_set.homeName, sizeof g_set.homeName);
  g_set.pendMode = s_prefs.getUChar("pendMode", PEND_NONE) % 3;
  s_prefs.getString("pendQ", g_set.pendQuery, sizeof g_set.pendQuery);
  s_prefs.end();
  g_set.rangeIdx = g_set.defaultRange;
}

void saveNow() {
  s_prefs.begin("radar", false);
  s_prefs.putUChar("layer", g_set.layer);
  s_prefs.putUChar("defRange", g_set.defaultRange);
  s_prefs.putUChar("theme", g_set.theme);
  s_prefs.putBool("autoNight", g_set.autoNight);
  s_prefs.putUChar("nightTh", g_set.nightTheme);
  s_prefs.putUShort("facing", g_set.facing);
  s_prefs.putUChar("uDist", g_set.distUnit);
  s_prefs.putUChar("uAlt", g_set.altUnit);
  s_prefs.putUChar("uSpd", g_set.spdUnit);
  s_prefs.putBool("encRev", g_set.encReversed);
  s_prefs.putUChar("sweep", g_set.sweep);
  s_prefs.putUChar("gVis", g_set.groundVis);
  s_prefs.putUChar("gStyle", g_set.groundStyle);
  s_prefs.putUChar("altMin", g_set.altMin);
  s_prefs.putUChar("altMax", g_set.altMax);
  s_prefs.putUChar("catMask", g_set.catMask);
  s_prefs.putBool("emergOnly", g_set.emergOnly);
  s_prefs.putUChar("refresh", g_set.refreshSec);
  s_prefs.putBool("setupDone", g_set.setupDone);
  s_prefs.putBool("hasHome", g_set.hasHome);
  s_prefs.putFloat("homeLat", g_set.homeLat);
  s_prefs.putFloat("homeLon", g_set.homeLon);
  s_prefs.putString("homeName", g_set.homeName);
  s_prefs.putUChar("pendMode", g_set.pendMode);
  s_prefs.putString("pendQ", g_set.pendQuery);
  s_prefs.end();
  s_dirty = false;
  Serial.println("[set] saved");
}

void touch() { s_dirty = true; s_dirtyMs = millis(); }

void loop(uint32_t now) {
  if (s_dirty && now - s_dirtyMs >= SETTINGS_SAVE_DELAY_MS) saveNow();
}

void setHome(float lat, float lon, const char* name) {
  g_set.hasHome = true;
  g_set.homeLat = lat;
  g_set.homeLon = lon;
  strlcpy(g_set.homeName, name ? name : "", sizeof g_set.homeName);
  g_set.pendMode = PEND_NONE;
  g_set.pendQuery[0] = 0;
  s_homeVer++;
  saveNow();
  Serial.printf("[set] home = %.4f, %.4f (%s)\n", lat, lon, g_set.homeName);
}
uint32_t homeVersion() { return s_homeVer; }

// Wi-Fi credentials are read from NVS once and cached (hasWifi() is called every frame).
static String s_ssid, s_pass;
static bool s_wifiLoaded = false;

static void loadWifi() {
  if (s_wifiLoaded) return;
  s_wifiLoaded = true;
  s_prefs.begin("wifi", false);  // read-write so the namespace is created if missing
  s_ssid = s_prefs.getString("ssid", "");
  s_pass = s_prefs.getString("pass", "");
  s_prefs.end();
}

String wifiSsid() { loadWifi(); return s_ssid; }
String wifiPass() { loadWifi(); return s_pass; }
bool hasWifi() { loadWifi(); return s_ssid.length() > 0; }

void setWifi(const String& ssid, const String& pass) {
  s_prefs.begin("wifi", false);
  s_prefs.putString("ssid", ssid);
  s_prefs.putString("pass", pass);
  s_prefs.end();
  s_ssid = ssid;
  s_pass = pass;
  s_wifiLoaded = true;
}

void clearWifi() {
  s_prefs.begin("wifi", false);
  s_prefs.clear();
  s_prefs.end();
  s_ssid = s_pass = "";
  s_wifiLoaded = true;
}

void factoryReset() {
  Serial.println("[set] FACTORY RESET");
  WiFi.disconnect(true, true);
  nvs_flash_erase();
  nvs_flash_init();
  delay(300);
  ESP.restart();
}
}  // namespace Settings

namespace Units {
static String num(float v) {
  char b[16];
  if (v < 9.95f) snprintf(b, sizeof b, "%.1f", v);
  else snprintf(b, sizeof b, "%.0f", v);
  size_t n = strlen(b);
  if (n > 2 && b[n - 1] == '0' && b[n - 2] == '.') b[n - 2] = 0;  // "2.0" -> "2"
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

bool parseCoords(const char* text, float& lat, float& lon) {
  float v[2];
  int n = 0;
  const char* p = text;
  while (*p && n < 2) {
    if ((*p >= '0' && *p <= '9') || ((*p == '-' || *p == '+' || *p == '.') && p[1] && (isdigit(p[1]) || p[1] == '.'))) {
      char* end;
      v[n] = strtof(p, &end);
      p = end;
      // optional hemisphere letter after the number (skip degree signs / spaces)
      const char* q = p;
      while (*q && !isalnum((unsigned char)*q) && *q != '-' && *q != '+' && *q != ',') q++;
      char h = toupper((unsigned char)*q);
      if (h == 'S' || h == 'W') { v[n] = -fabsf(v[n]); p = q + 1; }
      else if (h == 'N' || h == 'E') { p = q + 1; }
      n++;
    } else {
      p++;
    }
  }
  if (n != 2 || v[0] < -90 || v[0] > 90 || v[1] < -180 || v[1] > 180) return false;
  if (v[0] == 0 && v[1] == 0) return false;
  lat = v[0];
  lon = v[1];
  return true;
}
