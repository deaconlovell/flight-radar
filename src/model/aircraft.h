#pragma once
#include <Arduino.h>
#include "config.h"

// One aircraft as reported by the data source (ADSBExchange v2 fields).
struct AcReport {
  char hex[8] = "";         // may start with ~ for non-ICAO (TIS-B) targets
  char flight[9] = "";
  char reg[10] = "";
  char type[5] = "";
  char desc[32] = "";
  char op[32] = "";
  uint16_t year = 0;
  bool ground = false;
  bool hasAlt = false;
  int32_t alt = 0;          // alt_baro, feet
  bool hasAltGeom = false;
  int32_t altGeom = 0;
  float gs = NAN;           // knots
  float track = NAN;        // degrees true
  bool hasBaroRate = false;
  int16_t baroRate = 0;     // ft/min
  char squawk[5] = "";
  char cat[3] = "";
  bool emergency = false;   // `emergency` field set to something other than "none"
  char emergKind[10] = "";  // the `emergency` value: general, lifeguard, minfuel, nordo, unlawful, downed
  float lat = NAN, lon = NAN;
  float seenPos = 0;        // seconds since position update
  float seen = 0;
};

// Filter groups from the ADS-B emitter category.
enum CatGroup : uint8_t { CAT_LARGE, CAT_LIGHT, CAT_HELI, CAT_OTHER };

struct TrailPt { float lat, lon; };

struct Aircraft {
  AcReport d;
  // smoothing
  float baseLat, baseLon;   // reported position advanced to repMs
  uint32_t repMs;
  float offLat, offLon;     // displayed-minus-reported at the moment the report arrived
  uint32_t easeMs;
  float trackFrom, trackDisp;
  // derived each frame
  float lat, lon, distNm, brg;
  // history of reported positions
  TrailPt trail[TRAIL_POINTS];
  uint8_t trailHead, trailLen;
  uint16_t batch;
  bool used;

  bool isEmergency() const;
  const char* emergencyText() const;  // "HIJACK", "RADIO FAILURE", "EMERGENCY"
  uint8_t altBand() const;            // 0 ground .. 4 high
  uint8_t catGroup() const;           // CAT_LARGE / CAT_LIGHT / CAT_HELI / CAT_OTHER
  const TrailPt& trailAt(int i) const { return trail[(trailHead + TRAIL_POINTS - trailLen + i) % TRAIL_POINTS]; }
};

namespace AircraftStore {
void begin();
void setHome(float lat, float lon);
float homeLat();
float homeLon();

void clear();                               // forget every aircraft (home moved)
void beginBatch();                          // start of a poll result
void put(const AcReport& r, uint32_t now);  // one aircraft from the poll
void endBatch(uint32_t now);                // drop aircraft missing from consecutive polls
void update(uint32_t now);                  // dead-reckon + ease, every frame

int capacity();
Aircraft* slot(int i);                      // nullptr if unused
int count();
int emergencyCount();
uint32_t lastBatchMs();
}  // namespace AircraftStore
