#include "simulator.h"
#include "config.h"
#include "model/aircraft.h"
#include "model/geo.h"

namespace Sim {
struct Fake {
  AcReport r;
  float lat, lon, alt, turn;  // turn rate deg/s
};

struct TypeInfo { const char* t; const char* desc; const char* cat; float gs; int altMin, altMax; };
static const TypeInfo TYPES[] = {
    {"B738", "BOEING 737-800", "A3", 440, 8000, 39000},
    {"A320", "AIRBUS A-320", "A3", 430, 8000, 38000},
    {"E75L", "EMBRAER ERJ-175", "A3", 410, 6000, 36000},
    {"B77W", "BOEING 777-300ER", "A5", 490, 25000, 41000},
    {"CRJ9", "BOMBARDIER CRJ-900", "A3", 400, 6000, 35000},
    {"B763", "BOEING 767-300", "A5", 460, 20000, 39000},
    {"C172", "CESSNA 172 SKYHAWK", "A1", 105, 1500, 6000},
    {"PC12", "PILATUS PC-12", "A1", 250, 4000, 24000},
    {"EC35", "EUROCOPTER EC-135", "A7", 120, 500, 2500},
};
static const char* AIRLINES[] = {"UAL", "AAL", "DAL", "SWA", "SKW", "ENY", "FDX", "UPS", "JBU", "RPA"};

static Fake* s_f = nullptr;
static float s_hLat, s_hLon;
static uint32_t s_lastMs = 0, s_lastPollMs = 0;

static float rnd(float a, float b) { return a + (b - a) * (esp_random() / 4294967295.0f); }

static void spawn(Fake& f, int idx, bool edge) {
  memset(&f.r, 0, sizeof f.r);
  f.r.gs = f.r.track = NAN;
  int ti = esp_random() % (sizeof TYPES / sizeof TYPES[0]);
  const TypeInfo& T = TYPES[ti];
  snprintf(f.r.hex, sizeof f.r.hex, "a%05lx", (unsigned long)(esp_random() & 0xFFFFF));
  if (T.cat[1] == '1' || T.cat[1] == '7')
    snprintf(f.r.flight, sizeof f.r.flight, "N%lu", (unsigned long)(100 + esp_random() % 900));
  else
    snprintf(f.r.flight, sizeof f.r.flight, "%s%lu", AIRLINES[esp_random() % 10],
             (unsigned long)(10 + esp_random() % 2900));
  snprintf(f.r.reg, sizeof f.r.reg, "N%luSM", (unsigned long)(100 + esp_random() % 900));
  strlcpy(f.r.type, T.t, sizeof f.r.type);
  strlcpy(f.r.desc, T.desc, sizeof f.r.desc);
  strlcpy(f.r.cat, T.cat, sizeof f.r.cat);
  strlcpy(f.r.op, "SIMULATED", sizeof f.r.op);
  f.r.year = 2000 + esp_random() % 24;
  snprintf(f.r.squawk, sizeof f.r.squawk, "%04lu", (unsigned long)(1000 + esp_random() % 6000));
  if (!strcmp(f.r.squawk, "7500") || !strcmp(f.r.squawk, "7600") || !strcmp(f.r.squawk, "7700"))
    strcpy(f.r.squawk, "1200");

  bool ground = idx < 3;  // a few taxiing near home
  float dist = ground ? rnd(0.3f, 3) : edge ? rnd(85, 100) : rnd(1, 95);
  float brg = rnd(0, 360);
  f.lat = s_hLat; f.lon = s_hLon;
  Geo::advance(f.lat, f.lon, brg, dist);
  if (ground) {
    f.r.ground = true;
    f.r.gs = rnd(0, 18);
    f.r.track = rnd(0, 360);
    f.alt = 0;
    f.turn = rnd(-6, 6);
  } else {
    f.r.gs = T.gs * rnd(0.85f, 1.05f);
    // edge spawns head roughly inward so they cross the screen
    f.r.track = edge ? fmodf(brg + 180 + rnd(-50, 50) + 360, 360) : rnd(0, 360);
    f.alt = rnd(T.altMin, T.altMax);
    f.turn = rnd(0, 1) < 0.3f ? rnd(-1.5f, 1.5f) : 0;
    f.r.hasBaroRate = true;
    f.r.baroRate = rnd(0, 1) < 0.5f ? 0 : (int16_t)rnd(-2000, 2000);
  }
}

void begin(float homeLat, float homeLon) {
  s_hLat = homeLat; s_hLon = homeLon;
  s_f = (Fake*)ps_calloc(SIM_AIRCRAFT, sizeof(Fake));
  for (int i = 0; i < SIM_AIRCRAFT; i++) spawn(s_f[i], i, false);
  s_lastMs = millis();
  s_lastPollMs = 0;
  Serial.printf("[sim] %d simulated aircraft around %.4f, %.4f\n", SIM_AIRCRAFT, homeLat, homeLon);
}

void setHome(float homeLat, float homeLon) {
  if (!s_f || (fabsf(homeLat - s_hLat) < 1e-4f && fabsf(homeLon - s_hLon) < 1e-4f)) return;
  s_hLat = homeLat;
  s_hLon = homeLon;
  for (int i = 0; i < SIM_AIRCRAFT; i++) spawn(s_f[i], i, false);
  s_lastPollMs = 0;  // report right away
  Serial.printf("[sim] re-centred on %.4f, %.4f\n", homeLat, homeLon);
}

void loop(uint32_t now) {
  if (!s_f) return;
  float dt = (now - s_lastMs) / 1000.0f;
  s_lastMs = now;

  // emergency demo: aircraft #3 squawks 7700 for 60 s out of every 3 minutes
  bool emerg = (now / 1000) % 180 < 60;

  for (int i = 0; i < SIM_AIRCRAFT; i++) {
    Fake& f = s_f[i];
    if (!isnan(f.r.track)) {
      f.r.track = fmodf(f.r.track + f.turn * dt + 360, 360);
      Geo::advance(f.lat, f.lon, f.r.track, f.r.gs * dt / 3600.0f);
    }
    if (!f.r.ground) {
      f.alt += f.r.baroRate * dt / 60.0f;
      if (f.alt < 800 || f.alt > 41000) f.r.baroRate = -f.r.baroRate;
    }
    if (i == 3) strcpy(f.r.squawk, emerg ? "7700" : "4521");
    float d, b;
    Geo::distBrg(s_hLat, s_hLon, f.lat, f.lon, d, b);
    if (d > 110 || (f.r.ground && d > 5)) spawn(f, i, !f.r.ground);
  }

  if (s_lastPollMs && now - s_lastPollMs < SIM_POLL_MS) return;
  s_lastPollMs = now;
  AircraftStore::beginBatch();
  for (int i = 0; i < SIM_AIRCRAFT; i++) {
    Fake& f = s_f[i];
    AcReport r = f.r;
    r.hasAlt = true;
    r.alt = lroundf(f.alt);
    r.seenPos = rnd(0, 2);
    // report a slightly old position, as the real feed does
    r.lat = f.lat; r.lon = f.lon;
    if (!isnan(r.track)) Geo::advance(r.lat, r.lon, r.track, -r.gs * r.seenPos / 3600.0f);
    AircraftStore::put(r, now);
  }
  AircraftStore::endBatch(now);
}
}  // namespace Sim
