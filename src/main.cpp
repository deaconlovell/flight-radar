// Flight Radar — main loop.
// Stage 4: live aircraft data (airplanes.live / adsb.lol), filters, emergencies.
// Serial commands: i = system info, r = reverse encoder, 1/2/4 = encoder steps per click, l = LED test.

#include <Arduino.h>
#include "config.h"
#include "display/display.h"
#include "input/encoder.h"
#include "sys/sysinfo.h"
#include "settings/settings.h"
#include "model/aircraft.h"
#include "sim/simulator.h"
#include "map/mapdata.h"
#include "ui/radar_view.h"
#include "ui/ui.h"
#include "ui/flow.h"
#include "net/net.h"
#include "net/worker.h"
#include "net/feed.h"
#include "web/web.h"

static void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 'r':
        g_set.encReversed = !g_set.encReversed;
        Encoder::setReversed(g_set.encReversed);
        Settings::touch();
        Serial.printf("[enc] reversed = %d\n", g_set.encReversed);
        break;
      case '1': case '2': case '4':
        Encoder::setStepsPerDetent(c - '0');
        Serial.printf("[enc] steps per detent = %u\n", Encoder::stepsPerDetent());
        break;
      case 'i': SysInfo::printBoot(); break;
      case 'l': SysInfo::ledBootTest(); break;
      default: break;
    }
  }
}

static void updateLed(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 40) return;
  last = now;
  if (AircraftStore::emergencyCount()) {  // gentle red pulse inside the case
    float p = 0.5f + 0.5f * sinf(now * (TWO_PI / 1200.0f));
    SysInfo::ledSet(LED_BRIGHTNESS * p, 0, 0);
  } else {
    SysInfo::ledSet(0, 0, 0);
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500) delay(10);

  SysInfo::ledSet(0, 0, 0);
  Settings::load();
  Encoder::begin();
  Encoder::setReversed(g_set.encReversed);
  bool fbOk = Display::begin();
  MapData::begin();
  RadarView::begin();
  AircraftStore::begin();
  AircraftStore::setHome(SIM_HOME_LAT, SIM_HOME_LON);
#if SIM_ENABLED
  Sim::begin(SIM_HOME_LAT, SIM_HOME_LON);
#endif
  UI::begin();
  Net::begin();
  Worker::begin();
  Feed::begin();
  Web::begin();
  Web::setOtaDraw(UI::drawOta);
  Flow::begin();

  SysInfo::printBoot();
  if (!fbOk) Serial.println("!! frame buffer allocation in PSRAM failed");
  Serial.println("Serial cmds: i=info, r=reverse knob, 1/2/4=steps per click, l=LED test");
  enableLoopWDT();
}

void loop() {
  uint32_t now = millis();
  Encoder::poll();
  handleSerial();
#if SIM_ENABLED
  Sim::loop(now);
#endif
  Net::loop(now);
  Feed::loop(now);
  MapData::loop();
  Web::loop();
  Flow::loop(now);
  AircraftStore::update(now);
  UI::loop(now);
  Settings::loop(now);
  updateLed(now);

  static uint32_t lastStatus = 0;
  if (now - lastStatus >= STATUS_PRINT_MS) {
    lastStatus = now;
    SysInfo::printStatus();
  }
}
