#pragma once
#include <Arduino.h>

// Map pack (data/map.bin in LittleFS, built by tools/build_map.py). Only the part around home is kept
// in memory, as local x/y offsets from home (east/north, units of 1/MAP_UNITS_PER_NM nm).
#define MAP_UNITS_PER_NM 50
#define MAP_LOAD_RADIUS_NM 150

namespace MapData {
enum Layer : uint8_t { COAST = 0, LAKES = 1, COUNTRY = 2, STATE = 3 };

struct Line { uint8_t layer; uint16_t n; uint32_t first; };  // n points from point index `first`
struct Airport {
  int16_t x, y;   // map units from home
  uint8_t size;   // 2 large, 1 medium
  char code[5];   // IATA if it has one, else ICAO
  char name[40];
};

void begin();          // mount LittleFS and check the pack
void loop();           // (re)loads the area around home when home changes
bool present();        // a valid pack is in flash
bool loaded();         // the area around home is in memory
uint32_t version();    // changes whenever loaded data changes

int lineCount();
const Line& line(int i);
const int16_t* points();  // x,y pairs
int airportCount();
const Airport& airport(int i);
const Airport* nearestAirport(float* distNm = nullptr);

String status();       // for the INFO screen
}  // namespace MapData
