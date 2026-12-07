#include "ui.h"
#include "gfx_util.h"
#include "theme.h"
#include "radar_view.h"
#include "input/encoder.h"
#include "settings/settings.h"
#include "config.h"

namespace UI {
static ScreenId s_cur = ScreenId::Radar;
static ScreenId s_beforeMenu = ScreenId::Radar;
static uint32_t s_lastInput = 0;
static String s_toast;
static bool s_toastBig = false;
static uint32_t s_toastUntil = 0;

void begin() {
  s_lastInput = millis();
  screenFor(s_cur)->enter();
}

void go(ScreenId id) {
  if (id == s_cur) return;
  screenFor(s_cur)->leave();
  s_cur = id;
  screenFor(s_cur)->enter();
  Serial.printf("[ui] screen %u\n", (unsigned)id);
}

void openMenu() {
  if (s_cur == ScreenId::Menu) return;
  s_beforeMenu = s_cur;
  go(ScreenId::Menu);
}

void closeMenu() { go(s_beforeMenu); }
ScreenId current() { return s_cur; }

void toast(const String& text, bool big) {
  s_toast = text;
  s_toastBig = big;
  s_toastUntil = millis() + TOAST_MS;
}

static void drawToast(LGFX_Sprite& fb, uint32_t now) {
  if (!s_toast.length() || (int32_t)(now - s_toastUntil) >= 0) return;
  const Theme& t = Themes::cur();
  if (s_toastBig)
    G::textBox(fb, s_toast.c_str(), SCREEN_CX, SCREEN_CY, &fonts::FreeSansBold12pt7b, G::c(t.text),
               G::c(t.panel), G::c(t.highlight), 12, 8);
  else
    G::textBox(fb, s_toast.c_str(), SCREEN_CX, SCREEN_CY + 48, &fonts::FreeSans9pt7b, G::c(t.text),
               G::c(t.panel), G::c(t.ring));
}

// After a few seconds of holding the button, warn that a 10 s hold erases everything.
static void drawHoldReset(LGFX_Sprite& fb) {
  uint32_t held = Encoder::heldMs();
  if (held < 3000) return;
  const Theme& t = Themes::cur();
  float f = min(1.0f, (held - 3000) / (float)(BTN_RESET_MS - 3000));
  fb.fillRoundRect(SCREEN_CX - 78, SCREEN_CY - 40, 156, 80, 12, G::c(t.panel));
  fb.drawRoundRect(SCREEN_CX - 78, SCREEN_CY - 40, 156, 80, 12, G::c(t.highlight));
  fb.setTextDatum(middle_center);
  fb.setFont(&fonts::Font2);
  fb.setTextColor(G::c(t.text));
  fb.drawString("Keep holding to", SCREEN_CX, SCREEN_CY - 22);
  fb.drawString("erase everything", SCREEN_CX, SCREEN_CY - 6);
  fb.setTextColor(G::c(t.dim));
  fb.drawString("Let go to cancel", SCREEN_CX, SCREEN_CY + 10);
  fb.fillRect(SCREEN_CX - 60, SCREEN_CY + 26, 120, 6, G::c(t.bg));
  fb.fillRect(SCREEN_CX - 60, SCREEN_CY + 26, 120 * f, 6, G::c(t.highlight));
}

void loop(uint32_t now) {
  Screen* sc = screenFor(s_cur);

  switch (Encoder::takeButton()) {
    case Encoder::Button::Long:
      s_lastInput = now;
      if (s_cur == ScreenId::Menu) closeMenu();
      else openMenu();
      break;
    case Encoder::Button::Short:
      s_lastInput = now;
      sc->onPress();
      break;
    case Encoder::Button::Hold10s: {
      // fallback factory reset when Settings can't be reached
      const Theme& t = Themes::cur();
      LGFX_Sprite& fb = Display::fb;
      fb.fillScreen(G::c(t.bg));
      G::textBox(fb, "Erasing...", SCREEN_CX, SCREEN_CY, &fonts::FreeSansBold9pt7b, G::c(t.text),
                 G::c(t.panel), G::c(t.highlight), 12, 6);
      Display::present();
      Settings::factoryReset();
      break;
    }
    default: break;
  }
  int steps = Encoder::takeSteps();
  if (steps) {
    s_lastInput = now;
    screenFor(s_cur)->onRotate(steps);
  }

  sc = screenFor(s_cur);
  if (sc->timesOut() && now - s_lastInput > IDLE_TIMEOUT_MS) {
    Serial.println("[ui] idle -> radar");
    go(ScreenId::Radar);
    sc = screenFor(s_cur);
  }

  LGFX_Sprite& fb = Display::fb;
  sc->draw(fb, now);
  if (!sc->showsAircraft()) RadarView::drawEmergencyRim(fb, now);
  drawToast(fb, now);
  drawHoldReset(fb);
  Display::present();
}

void drawOta(uint32_t written, uint32_t total) {
  const Theme& t = Themes::cur();
  LGFX_Sprite& fb = Display::fb;
  fb.fillScreen(G::c(t.bg));
  float f = total ? min(1.0f, written / (float)total) : 0;
  fb.drawCircle(SCREEN_CX, SCREEN_CY, 70, G::c(t.ring));
  if (f > 0) fb.fillArc(SCREEN_CX, SCREEN_CY, 70, 64, -90, -90 + 360 * f, G::c(t.highlight));
  fb.setTextDatum(middle_center);
  fb.setFont(&fonts::FreeSansBold9pt7b);
  fb.setTextColor(G::c(t.text));
  fb.drawString("Updating", SCREEN_CX, SCREEN_CY - 14);
  char b[16];
  if (total) snprintf(b, sizeof b, "%d%%", (int)(f * 100));
  else snprintf(b, sizeof b, "%lu KB", (unsigned long)written / 1024);
  fb.setFont(&fonts::Font2);
  fb.setTextColor(G::c(t.dim));
  fb.drawString(b, SCREEN_CX, SCREEN_CY + 10);
  fb.drawString("Don't unplug", SCREEN_CX, SCREEN_CY + 30);
  Display::present();
}
}  // namespace UI
