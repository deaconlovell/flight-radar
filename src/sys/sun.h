#pragma once
#include <Arduino.h>

// Sun position from the home location and NTP time (UTC, so no timezone is needed).
namespace Sun {
float elevation(float lat, float lon, time_t utc);  // degrees above the horizon
bool timeValid();                                  // NTP time has arrived
bool isNight();                                    // sun below the horizon at home (cached ~30 s)
}  // namespace Sun
