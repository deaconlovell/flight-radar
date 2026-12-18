#pragma once
#include "display/display.h"

enum class ScreenId : uint8_t {
  Radar, Menu, Aircraft, Filters, Themes, Settings, Info, AircraftInfo,
  // setup & dialogs (screens_setup.cpp)
  Welcome, WifiStatus, Choice, FacingHelp, Facing, QR, Done,
  COUNT
};

class Screen {
 public:
  virtual ~Screen() {}
  virtual void enter() {}
  virtual void leave() {}
  virtual void onRotate(int steps) {}
  virtual void onPress() {}
  virtual void draw(LGFX_Sprite& fb, uint32_t now) = 0;
  virtual bool timesOut() const { return true; }       // return to radar after idle
  virtual bool showsAircraft() const { return false; } // otherwise emergencies show on the rim
};

namespace UI {
void begin();
void loop(uint32_t now);  // input, timeouts, draw, present
void go(ScreenId id);
void openMenu();
void closeMenu();          // back to the screen the menu was opened from
ScreenId current();
void toast(const String& text, bool big = false);
void drawOta(uint32_t written, uint32_t total);  // painted directly while an update uploads
}  // namespace UI

// screen instances (screens.cpp)
Screen* screenFor(ScreenId id);
