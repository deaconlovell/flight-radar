#include "gfx_util.h"

namespace G {
void triangle(LGFX_Sprite& s, float x, float y, float headingDeg, float size, uint16_t col,
              bool outline) {
  float a = (headingDeg - 90) * DEG_TO_RAD;  // 0 deg = up
  float ca = cosf(a), sa = sinf(a);
  auto P = [&](float px, float py, int32_t& ox, int32_t& oy) {
    ox = lroundf(x + px * ca - py * sa);
    oy = lroundf(y + px * sa + py * ca);
  };
  int32_t x0, y0, x1, y1, x2, y2;
  P(size, 0, x0, y0);
  P(-size * 0.75f, size * 0.62f, x1, y1);
  P(-size * 0.75f, -size * 0.62f, x2, y2);
  if (outline) s.drawTriangle(x0, y0, x1, y1, x2, y2, col);
  else s.fillTriangle(x0, y0, x1, y1, x2, y2, col);
}

void dim(LGFX_Sprite& s) {
  uint32_t* p = (uint32_t*)s.getBuffer();
  size_t n = (size_t)s.width() * s.height() / 2;
  for (size_t i = 0; i < n; i++) {
    uint32_t v = p[i];  // two byte-swapped RGB565 pixels
    v = ((v & 0x00FF00FF) << 8) | ((v >> 8) & 0x00FF00FF);
    v = (v >> 1) & 0x7BEF7BEF;
    v = ((v & 0x00FF00FF) << 8) | ((v >> 8) & 0x00FF00FF);
    p[i] = v;
  }
}

void marquee(LGFX_Sprite& s, const char* txt, int x0, int y, int w, uint8_t align) {
  if (w <= 4 || !txt || !txt[0]) return;
  int tw = s.textWidth(txt);
  if (tw <= w) {  // fits: plain text
    s.setTextDatum(align == 0 ? middle_left : align == 2 ? middle_right : middle_center);
    s.drawString(txt, align == 0 ? x0 : align == 2 ? x0 + w : x0 + w / 2, y);
    return;
  }
  // too long: clip to the box and glide back and forth, pausing at each end
  int h = s.fontHeight();
  int32_t cx, cy, cw, ch;
  s.getClipRect(&cx, &cy, &cw, &ch);
  int nx = max<int>(x0, cx), ny = max<int>(y - h / 2 - 2, cy);
  int nr = min<int>(x0 + w, cx + cw), nb = min<int>(y + h / 2 + 3, cy + ch);
  if (nr <= nx || nb <= ny) return;
  s.setClipRect(nx, ny, nr - nx, nb - ny);
  const uint32_t PAUSE = 1400, PX_PER_S = 28;
  int over = tw - w + 2;
  uint32_t glide = over * 1000UL / PX_PER_S;
  uint32_t t = millis() % (2 * (PAUSE + glide));
  int off;
  if (t < PAUSE) off = 0;
  else if (t < PAUSE + glide) off = (t - PAUSE) * PX_PER_S / 1000;
  else if (t < 2 * PAUSE + glide) off = over;
  else off = over - (int)((t - 2 * PAUSE - glide) * PX_PER_S / 1000);
  s.setTextDatum(middle_left);
  s.drawString(txt, x0 - off, y);
  s.setClipRect(cx, cy, cw, ch);
}

void textBox(LGFX_Sprite& s, const char* txt, int cx, int cy, const lgfx::IFont* f, uint16_t fg,
             uint16_t bg, uint16_t border, int padX, int padY) {
  s.setFont(f);
  int w = s.textWidth(txt) + padX * 2;
  int h = s.fontHeight() + padY * 2;
  int maxW = halfChord(abs(cy - SCREEN_CY) + h / 2) * 2;
  if (w > maxW) w = maxW;
  s.fillRoundRect(cx - w / 2, cy - h / 2, w, h, 6, bg);
  s.drawRoundRect(cx - w / 2, cy - h / 2, w, h, 6, border);
  s.setTextColor(fg);
  marquee(s, txt, cx - w / 2 + padX, cy + 1, w - padX * 2, 1);  // scrolls if it doesn't fit
}

void chevronLeft(LGFX_Sprite& s, int x, int y, int h, uint16_t col) {
  for (int k = 0; k < 2; k++) {
    s.drawLine(x + h / 2 + k, y - h / 2, x + k, y, col);
    s.drawLine(x + k, y, x + h / 2 + k, y + h / 2, col);
  }
}

// Menu icons: 0 radar, 1 aircraft, 2 filters, 3 themes, 4 settings, 5 info
void icon(LGFX_Sprite& s, int id, int x, int y, int r, uint16_t col, uint16_t bg) {
  switch (id) {
    case 0:  // radar
      s.drawCircle(x, y, r, col);
      s.drawCircle(x, y, r - 1, col);
      s.drawCircle(x, y, r * 0.55f, col);
      s.fillCircle(x, y, max(2, r / 7), col);
      for (int k = -1; k <= 1; k++) s.drawLine(x, y + k, x + r * 0.7f, y - r * 0.7f + k, col);
      break;
    case 1: {  // aircraft (top view)
      float w = max(2.0f, r * 0.22f);
      s.fillRoundRect(x - w / 2, y - r, w, r * 2, w / 2, col);
      s.fillTriangle(x, y - r * 0.35f, x - r, y + r * 0.2f, x + r, y + r * 0.2f, col);
      s.fillTriangle(x, y + r * 0.45f, x - r * 0.45f, y + r * 0.95f, x + r * 0.45f, y + r * 0.95f, col);
      break;
    }
    case 2:  // filter funnel
      s.fillTriangle(x - r, y - r * 0.75f, x + r, y - r * 0.75f, x, y + r * 0.2f, col);
      s.fillRect(x - r * 0.16f, y, r * 0.32f + 1, r * 0.85f, col);
      break;
    case 3:  // palette
      s.fillCircle(x, y, r, col);
      s.fillCircle(x + r * 0.35f, y + r * 0.4f, r * 0.24f, bg);
      s.fillCircle(x - r * 0.45f, y - r * 0.2f, r * 0.2f, lgfx::color565(230, 60, 60));
      s.fillCircle(x, y - r * 0.55f, r * 0.2f, lgfx::color565(60, 200, 80));
      s.fillCircle(x + r * 0.45f, y - r * 0.2f, r * 0.2f, lgfx::color565(60, 120, 255));
      break;
    case 4:  // gear
      for (int k = 0; k < 8; k++) {
        float a = k * 45 * DEG_TO_RAD;
        s.fillCircle(x + r * 0.78f * cosf(a), y + r * 0.78f * sinf(a), max(2.0f, r * 0.2f), col);
      }
      s.fillCircle(x, y, r * 0.72f, col);
      s.fillCircle(x, y, r * 0.3f, bg);
      break;
    default:  // info
      s.drawCircle(x, y, r, col);
      s.drawCircle(x, y, r - 1, col);
      s.fillCircle(x, y - r * 0.45f, max(2.0f, r * 0.13f), col);
      s.fillRect(x - r * 0.1f, y - r * 0.18f, max(2.0f, r * 0.2f), r * 0.75f, col);
      break;
  }
}
}  // namespace G
