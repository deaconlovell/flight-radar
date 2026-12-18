#include "aircraft.h"
#include "geo.h"
#include "ui/gfx_util.h"

bool Aircraft::isEmergency() const {
  return d.emergency || !strcmp(d.squawk, "7500") || !strcmp(d.squawk, "7600") ||
         !strcmp(d.squawk, "7700");
}

const char* Aircraft::emergencyText() const {
  if (!strcmp(d.squawk, "7500") || !strcmp(d.emergKind, "unlawful")) return "HIJACK";
  if (!strcmp(d.squawk, "7600") || !strcmp(d.emergKind, "nordo")) return "RADIO FAILURE";
  if (!strcmp(d.emergKind, "lifeguard")) return "MEDICAL";
  if (!strcmp(d.emergKind, "minfuel")) return "LOW FUEL";
  if (!strcmp(d.emergKind, "downed")) return "AIRCRAFT DOWN";
  return "EMERGENCY";
}

uint8_t Aircraft::altBand() const {
  if (d.ground) return 0;
  if (!d.hasAlt) return 2;
  if (d.alt < 5000) return 1;
  if (d.alt < 15000) return 2;
  if (d.alt < 30000) return 3;
  return 4;
}

// ADS-B emitter categories: A1 light, A2 small, A3 large, A4 B757, A5 heavy, A6 high-performance,
// A7 rotorcraft, B1 glider, B4 ultralight, B6 drone, C* ground vehicles/obstacles.
uint8_t Aircraft::catGroup() const {
  const char* c = d.cat;
  if (c[0] == 'A') {
    if (c[1] == '7') return CAT_HELI;
    if (c[1] == '1') return CAT_LIGHT;
    if (c[1] >= '2' && c[1] <= '6') return CAT_LARGE;
  }
  if (c[0] == 'B' && (c[1] == '1' || c[1] == '4')) return CAT_LIGHT;
  return CAT_OTHER;
}

namespace AircraftStore {
static Aircraft* s_ac = nullptr;
static float s_homeLat = 0, s_homeLon = 0;
static uint16_t s_batch = 0;
static uint32_t s_lastBatchMs = 0;
static int s_count = 0, s_emerg = 0;

void begin() {
  s_ac = (Aircraft*)ps_calloc(MAX_AIRCRAFT, sizeof(Aircraft));
  if (!s_ac) s_ac = (Aircraft*)calloc(MAX_AIRCRAFT, sizeof(Aircraft));
  Serial.printf("[ac] store: %u slots x %u bytes\n", MAX_AIRCRAFT, (unsigned)sizeof(Aircraft));
}

void setHome(float lat, float lon) { s_homeLat = lat; s_homeLon = lon; }
float homeLat() { return s_homeLat; }
float homeLon() { return s_homeLon; }

// Position on the dead-reckoned path (without easing offset).
static void predicted(const Aircraft& a, uint32_t now, float& lat, float& lon) {
  lat = a.baseLat;
  lon = a.baseLon;
  if (!isnan(a.d.gs) && !isnan(a.d.track) && a.d.gs > 0.5f) {
    float dt = (int32_t)(now - a.repMs) / 1000.0f;
    if (dt > 90) dt = 90;  // don't run away if updates stop
    Geo::advance(lat, lon, a.d.track, a.d.gs * dt / 3600.0f);
  }
}

static void computeDisplay(Aircraft& a, uint32_t now) {
  float lat, lon;
  predicted(a, now, lat, lon);
  float k = 1.0f - G::ease((now - a.easeMs) / (float)EASE_MS);
  a.lat = lat + a.offLat * k;
  a.lon = lon + a.offLon * k;
  float tr = isnan(a.d.track) ? a.trackFrom : a.d.track;
  a.trackDisp = tr - Geo::angDiff(tr, a.trackFrom) * k;
  if (a.trackDisp < 0) a.trackDisp += 360;
  Geo::distBrg(s_homeLat, s_homeLon, a.lat, a.lon, a.distNm, a.brg);
}

static void pushTrail(Aircraft& a, float lat, float lon) {
  if (a.trailLen) {
    const TrailPt& last = a.trailAt(a.trailLen - 1);
    if (fabsf(last.lat - lat) < 0.0005f && fabsf(last.lon - lon) < 0.0005f) return;
  }
  a.trail[a.trailHead] = {lat, lon};
  a.trailHead = (a.trailHead + 1) % TRAIL_POINTS;
  if (a.trailLen < TRAIL_POINTS) a.trailLen++;
}

void clear() {
  if (!s_ac) return;
  for (int i = 0; i < MAX_AIRCRAFT; i++) s_ac[i].used = false;
  s_count = s_emerg = 0;
}

void beginBatch() { s_batch++; }

void put(const AcReport& r, uint32_t now) {
  if (!s_ac || isnan(r.lat) || isnan(r.lon) || r.seenPos > STALE_POS_S || !r.hex[0]) return;

  // reported position, advanced over its age so it lines up with "now"
  float bLat = r.lat, bLon = r.lon;
  if (!isnan(r.gs) && !isnan(r.track) && r.seenPos > 0)
    Geo::advance(bLat, bLon, r.track, r.gs * r.seenPos / 3600.0f);

  Aircraft* a = nullptr;
  Aircraft* freeSlot = nullptr;
  for (int i = 0; i < MAX_AIRCRAFT; i++) {
    if (s_ac[i].used) {
      if (!strcmp(s_ac[i].d.hex, r.hex)) { a = &s_ac[i]; break; }
    } else if (!freeSlot) {
      freeSlot = &s_ac[i];
    }
  }

  if (a) {  // known aircraft: glide from where it is drawn now to the new position
    computeDisplay(*a, now);
    a->trackFrom = a->trackDisp;
    a->offLat = a->lat - bLat;
    a->offLon = a->lon - bLon;
    a->easeMs = now;
    // a jump of more than ~5 nm is a data glitch or a re-acquired target: snap instead
    if (fabsf(a->offLat) > 0.08f || fabsf(a->offLon) > 0.12f) a->offLat = a->offLon = 0;
  } else {
    if (!freeSlot) {  // full: replace the farthest aircraft if the new one is nearer
      float d, b;
      Geo::distBrg(s_homeLat, s_homeLon, r.lat, r.lon, d, b);
      Aircraft* far = nullptr;
      for (int i = 0; i < MAX_AIRCRAFT; i++)
        if (!far || s_ac[i].distNm > far->distNm) far = &s_ac[i];
      if (!far || far->distNm <= d) return;
      freeSlot = far;
    }
    a = freeSlot;
    memset(a, 0, sizeof(Aircraft));
    a->used = true;
    a->easeMs = now - EASE_MS;
    a->trackFrom = isnan(r.track) ? 0 : r.track;
  }

  a->d = r;
  a->baseLat = bLat;
  a->baseLon = bLon;
  a->repMs = now;
  a->batch = s_batch;
  pushTrail(*a, bLat, bLon);
  computeDisplay(*a, now);
}

void endBatch(uint32_t now) {
  s_lastBatchMs = now;
  for (int i = 0; i < MAX_AIRCRAFT; i++) {
    Aircraft& a = s_ac[i];
    // missing from two consecutive polls -> gone
    if (a.used && (uint16_t)(s_batch - a.batch) >= 2) a.used = false;
  }
}

void update(uint32_t now) {
  if (!s_ac) return;
  int n = 0, e = 0;
  for (int i = 0; i < MAX_AIRCRAFT; i++) {
    Aircraft& a = s_ac[i];
    if (!a.used) continue;
    if ((now - a.repMs) / 1000.0f + a.d.seenPos > STALE_POS_S) { a.used = false; continue; }
    computeDisplay(a, now);
    n++;
    if (a.isEmergency()) e++;
  }
  s_count = n;
  s_emerg = e;
}

int capacity() { return s_ac ? MAX_AIRCRAFT : 0; }
Aircraft* slot(int i) { return (s_ac && s_ac[i].used) ? &s_ac[i] : nullptr; }
int count() { return s_count; }
int emergencyCount() { return s_emerg; }
uint32_t lastBatchMs() { return s_lastBatchMs; }
}  // namespace AircraftStore
