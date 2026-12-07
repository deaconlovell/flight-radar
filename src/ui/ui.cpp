#include "ui.h"
#include "gfx_util.h"
#include "theme.h"
#include "radar_view.h"
#include "input/encoder.h"
#include "settings/settings.h"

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
    case Encoder::Button::Hold10s:
      s_lastInput = now;
      toast("Factory reset: stage 3");
      Serial.println("[btn] 10 s hold: factory reset is implemented in stage 3");
      break;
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
  Display::present();
}
}  // namespace UI
