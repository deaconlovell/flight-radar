#pragma once
#include "display/display.h"
#include "config.h"

namespace G {
inline uint16_t c(uint32_t rgb) {
  return lgfx::color565((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}
inline uint32_t mix(uint32_t a, uint32_t b, float t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  auto ch = [&](int s) {
    float x = ((a >> s) & 0xFF) + (((int)((b >> s) & 0xFF) - (int)((a >> s) & 0xFF)) * t);
    return (uint32_t)(x + 0.5f) << s;
  };
  return ch(16) | ch(8) | ch(0);
}
inline uint16_t cm(uint32_t a, uint32_t b, float t) { return c(mix(a, b, t)); }

// half-width of the safe circle at a vertical offset from the centre
inline int halfChord(int dy) {
  int r2 = SAFE_RADIUS * SAFE_RADIUS - dy * dy;
  return r2 > 0 ? (int)sqrtf((float)r2) : 0;
}

inline float ease(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }

void triangle(LGFX_Sprite& s, float x, float y, float headingDeg, float size, uint16_t col,
              bool outline = false);
void dim(LGFX_Sprite& s);  // halve the brightness of the whole frame
// Text in a box [x0, x0+w] centred on y, in the current font and colour. align: 0 left, 1 centre,
// 2 right. If it doesn't fit, it is clipped to the box and scrolls back and forth.
void marquee(LGFX_Sprite& s, const char* txt, int x0, int y, int w, uint8_t align = 1);
inline void marquee(LGFX_Sprite& s, const String& txt, int x0, int y, int w, uint8_t align = 1) {
  marquee(s, txt.c_str(), x0, y, w, align);
}
void textBox(LGFX_Sprite& s, const char* txt, int cx, int cy, const lgfx::IFont* f, uint16_t fg,
             uint16_t bg, uint16_t border, int padX = 8, int padY = 4);
void chevronLeft(LGFX_Sprite& s, int x, int y, int h, uint16_t col);
void icon(LGFX_Sprite& s, int id, int x, int y, int r, uint16_t col, uint16_t bg);
}  // namespace G
