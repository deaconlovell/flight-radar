#pragma once
#include <Arduino.h>

// Colours are 0xRRGGBB; convert with G::c() when drawing.
struct Theme {
  const char* name;
  uint32_t bg, ring, ringText, sweep, map, airport, text, dim, panel, highlight, trail, emergency;
  uint32_t alt[5];   // ground, <5k ft, <15k ft, <30k ft, >=30k ft
  bool sweepOn;      // theme default for the sweep line
  bool phosphor;     // afterglow on the sweep and blips
};

namespace Themes {
uint8_t count();
const Theme& get(uint8_t idx);
const Theme& cur();          // active theme (preview if one is set)
uint8_t curIndex();
void setPreview(int idx);    // -1 clears the preview
bool sweepVisible();         // theme default combined with the sweep setting
}  // namespace Themes
