#pragma once
#include "lgfx_gc9a01.h"

namespace Display {
extern LGFX lcd;
extern LGFX_Sprite fb;  // full 240x240 16-bit frame buffer in PSRAM

bool begin();      // false if the frame buffer could not be allocated
void present();    // push frame buffer to the panel
float fps();       // measured frames per second
float pushMs();    // time spent sending the frame to the panel
float frameMs();   // whole frame time
}  // namespace Display
