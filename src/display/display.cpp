#include "display.h"

namespace Display {
LGFX lcd;
LGFX_Sprite fb(&lcd);

static uint32_t s_frames = 0, s_fpsT0 = 0;
static float s_fps = 0;

bool begin() {
  lcd.init();
  lcd.setRotation(0);
  lcd.fillScreen(TFT_BLACK);

  fb.setPsram(true);
  fb.setColorDepth(16);
  if (!fb.createSprite(SCREEN_W, SCREEN_H)) {
    lcd.setTextColor(TFT_RED);
    lcd.drawCentreString("FB ALLOC FAIL", SCREEN_CX, SCREEN_CY, 2);
    return false;
  }
  fb.fillScreen(TFT_BLACK);
  s_fpsT0 = millis();
  return true;
}

void present() {
  fb.pushSprite(0, 0);
  s_frames++;
  uint32_t now = millis();
  if (now - s_fpsT0 >= 1000) {
    s_fps = s_frames * 1000.0f / (now - s_fpsT0);
    s_frames = 0;
    s_fpsT0 = now;
  }
}

float fps() { return s_fps; }
}  // namespace Display
