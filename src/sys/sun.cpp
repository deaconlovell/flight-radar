#include "sun.h"
#include <time.h>
#include "settings/settings.h"

namespace Sun {
float elevation(float lat, float lon, time_t utc) {
  // Low-precision solar position (Astronomical Almanac), good to ~0.01 deg: plenty for sunset.
  double n = utc / 86400.0 + 2440587.5 - 2451545.0;
  double L = fmod(280.460 + 0.9856474 * n, 360.0);
  double g = fmod(357.528 + 0.9856003 * n, 360.0) * DEG_TO_RAD;
  double lam = (L + 1.915 * sin(g) + 0.020 * sin(2 * g)) * DEG_TO_RAD;
  double eps = (23.439 - 0.0000004 * n) * DEG_TO_RAD;
  double ra = atan2(cos(eps) * sin(lam), cos(lam));
  double dec = asin(sin(eps) * sin(lam));
  double gmst = fmod(18.697374558 + 24.06570982441908 * n, 24.0);
  double ha = (gmst * 15.0 + lon) * DEG_TO_RAD - ra;
  double la = lat * DEG_TO_RAD;
  return asin(sin(la) * sin(dec) + cos(la) * cos(dec) * cos(ha)) * RAD_TO_DEG;
}

bool timeValid() { return time(nullptr) > 1700000000; }

bool isNight() {
  static uint32_t lastMs = 0;
  static bool night = false, have = false;
  uint32_t now = millis();
  if (have && now - lastMs < 30000) return night;
  lastMs = now;
  if (!g_set.hasHome || !timeValid()) { have = false; return night = false; }
  bool was = night;
  float e = elevation(g_set.homeLat, g_set.homeLon, time(nullptr));
  night = e < (was ? -0.4f : -0.833f);  // small hysteresis around sunset/sunrise
  if (!have || night != was) Serial.printf("[sun] elevation %.1f deg: %s\n", e, night ? "night" : "day");
  have = true;
  return night;
}
}  // namespace Sun
