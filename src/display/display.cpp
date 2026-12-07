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

static uint32_t s_pushUs = 0, s_frameUs = 0, s_lastPresentUs = 0;

void present() {
  uint32_t t0 = micros();
  fb.pushSprite(0, 0);
  uint32_t t1 = micros();
  s_pushUs = (s_pushUs * 7 + (t1 - t0)) / 8;
  if (s_lastPresentUs) s_frameUs = (s_frameUs * 7 + (t1 - s_lastPresentUs)) / 8;
  s_lastPresentUs = t1;
  s_frames++;
  uint32_t now = millis();
  if (now - s_fpsT0 >= 1000) {
    s_fps = s_frames * 1000.0f / (now - s_fpsT0);
    s_frames = 0;
    s_fpsT0 = now;
  }
}

float fps() { return s_fps; }
float pushMs() { return s_pushUs / 1000.0f; }
float frameMs() { return s_frameUs / 1000.0f; }
}  // namespace Display
