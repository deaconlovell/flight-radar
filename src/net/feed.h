#pragma once
#include <Arduino.h>

// Live aircraft data: polls airplanes.live (primary) or adsb.lol (fallback) on a background task,
// keeps the nearest MAX_AIRCRAFT, and hands each poll to the AircraftStore on the main loop.
namespace Feed {
void begin();
void loop(uint32_t now);          // main loop: schedule polls, apply finished results

void rangeChanged(uint32_t now);  // knob changed the range: refetch shortly after it stops
void homeChanged();               // new home location: clear and refetch now

bool everOk();
uint32_t lastOkMs();              // millis() of the last good poll (0 = never)
bool lastFailed();                // most recent poll attempt failed
const char* sourceName();         // source of the last good poll, or "-"
const char* lastError();          // "" if the last poll was fine
int lastTotal();                  // aircraft in the last response (before keeping the nearest)
int lastRadius();                 // nm asked for in the last request

// Route of one aircraft (looked up on demand, cached by callsign). Asking queues a lookup.
enum RouteState : uint8_t { ROUTE_NONE = 0, ROUTE_PENDING, ROUTE_FOUND, ROUTE_UNKNOWN, ROUTE_FAILED };
uint8_t route(const char* callsign, float lat, float lon, const char** text, bool* plausible);

// Photo of one airframe from planespotters.net (asked for on demand; one image held at a time,
// only while it is on screen). Asking queues a download.
enum PhotoState : uint8_t { PHOTO_NONE = 0, PHOTO_PENDING, PHOTO_LOADING, PHOTO_READY, PHOTO_NOPHOTO, PHOTO_FAILED };
static constexpr int PHOTO_W = 150, PHOTO_H = 100;  // photos are scaled to fit this box
struct PhotoInfo {
  const uint16_t* pix;  // decoded RGB565, w x h (fits PHOTO_W x PHOTO_H)
  uint16_t w, h;
  const char* by;    // photographer: must be shown next to the photo
  const char* link;  // photo page: must be reachable in one step (we show a QR code)
};
uint8_t photo(const char* hex, PhotoInfo* info);
void releasePhoto();  // call when the photo leaves the screen
}  // namespace Feed
