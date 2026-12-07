#pragma once
#include <math.h>

namespace Geo {
constexpr float EARTH_NM = 3440.065f;
constexpr float D2R = 0.017453292519943f;

// Great-circle distance (haversine) and initial bearing from point 1 to point 2.
inline void distBrg(float lat1, float lon1, float lat2, float lon2, float& distNm, float& brgDeg) {
  float p1 = lat1 * D2R, p2 = lat2 * D2R;
  float dp = (lat2 - lat1) * D2R, dl = (lon2 - lon1) * D2R;
  float a = sinf(dp / 2) * sinf(dp / 2) + cosf(p1) * cosf(p2) * sinf(dl / 2) * sinf(dl / 2);
  distNm = 2 * EARTH_NM * atan2f(sqrtf(a), sqrtf(1 - a));
  float y = sinf(dl) * cosf(p2);
  float x = cosf(p1) * sinf(p2) - sinf(p1) * cosf(p2) * cosf(dl);
  brgDeg = atan2f(y, x) / D2R;
  if (brgDeg < 0) brgDeg += 360;
}

// Move a point along a track by a short distance (flat-earth, fine for dead reckoning).
inline void advance(float& lat, float& lon, float trackDeg, float nm) {
  float t = trackDeg * D2R;
  float cl = cosf(lat * D2R);
  lat += nm * cosf(t) / 60.0f;
  if (cl > 0.01f) lon += nm * sinf(t) / (60.0f * cl);
}

inline float angDiff(float a, float b) {  // shortest signed a-b in degrees
  float d = fmodf(a - b + 540.0f, 360.0f) - 180.0f;
  return d;
}
}  // namespace Geo
