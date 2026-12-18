// AIRCRAFT mode: browse visible aircraft clockwise with a gliding selection ring, and an info view.
#include <vector>
#include "ui.h"
#include "gfx_util.h"
#include "theme.h"
#include "radar_view.h"
#include "settings/settings.h"
#include "model/aircraft.h"
#include "model/actypes.h"
#include "net/feed.h"

static constexpr int CX = SCREEN_CX, CY = SCREEN_CY;

namespace {
char s_selHex[8] = "";  // selected aircraft, shared by browse and info

Aircraft* findHex(const char* hex) {
  if (!hex[0]) return nullptr;
  for (int i = 0; i < AircraftStore::capacity(); i++) {
    Aircraft* a = AircraftStore::slot(i);
    if (a && !strcmp(a->d.hex, hex)) return a;
  }
  return nullptr;
}

// Browsable = passes the filters and sits inside the outer range ring.
bool selectable(const Aircraft* a, uint32_t now) {
  return a && RadarView::isVisible(*a, now) && a->distNm <= RadarView::rangeNm() * 1.02f;
}

float screenAngle(const Aircraft* a) { return fmodf(a->brg - g_set.facing + 720.0f, 360.0f); }

String compass(float deg) {
  static const char* P[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  int d = ((int)lroundf(deg) % 360 + 360) % 360;
  return String(P[((d + 22) % 360) / 45]) + " " + String(d);
}

Aircraft* nearest(uint32_t now) {
  Aircraft* best = nullptr;
  for (int i = 0; i < AircraftStore::capacity(); i++) {
    Aircraft* a = AircraftStore::slot(i);
    if (selectable(a, now) && (!best || a->distNm < best->distNm)) best = a;
  }
  return best;
}

int selectableCount(uint32_t now, int* indexOf, const Aircraft* sel) {
  // position of `sel` when sorted clockwise, for the "3 / 12" counter
  int n = 0, before = 0;
  float a0 = sel ? screenAngle(sel) : 0;
  for (int i = 0; i < AircraftStore::capacity(); i++) {
    Aircraft* a = AircraftStore::slot(i);
    if (!selectable(a, now)) continue;
    n++;
    if (sel && a != sel && screenAngle(a) < a0) before++;
  }
  if (indexOf) *indexOf = before;
  return n;
}
}  // namespace

// =====================================================================================
// BROWSE
// =====================================================================================
class AircraftScreen : public Screen {
  float _ringX = CX, _ringY = CY, _fromX = CX, _fromY = CY;
  uint32_t _animStart = 0;
  bool _anim = false, _haveRing = false;
  static constexpr uint32_t GLIDE_MS = 220;

  void select(Aircraft* a, uint32_t now) {
    if (!a) { s_selHex[0] = 0; return; }
    if (strcmp(a->d.hex, s_selHex) != 0 && _haveRing) {
      _fromX = _ringX;
      _fromY = _ringY;
      _animStart = now;
      _anim = true;
    }
    strlcpy(s_selHex, a->d.hex, sizeof s_selHex);
  }

  // Next aircraft clockwise (dir +1) or anticlockwise (dir -1) by screen angle.
  Aircraft* step(Aircraft* cur, int dir, uint32_t now) {
    if (!cur) return nearest(now);
    float a0 = screenAngle(cur);
    Aircraft* best = nullptr;
    float bestD = 1e9f;
    for (int i = 0; i < AircraftStore::capacity(); i++) {
      Aircraft* a = AircraftStore::slot(i);
      if (a == cur || !selectable(a, now)) continue;
      float d = dir > 0 ? fmodf(screenAngle(a) - a0 + 360.0f, 360.0f) : fmodf(a0 - screenAngle(a) + 360.0f, 360.0f);
      if (d < 0.01f) d += 360.0f;  // same bearing: reach it last, not stuck on it
      d += a->distNm * 1e-4f;      // tie-break by distance
      if (d < bestD) { bestD = d; best = a; }
    }
    return best ? best : cur;
  }

 public:
  void enter() override {
    uint32_t now = millis();
    Aircraft* a = findHex(s_selHex);
    if (!selectable(a, now)) a = nearest(now);
    _haveRing = false;
    _anim = false;
    select(a, now);
  }
  void onRotate(int steps) override {
    uint32_t now = millis();
    Aircraft* a = findHex(s_selHex);
    if (!selectable(a, now)) a = nullptr;
    int dir = steps > 0 ? 1 : -1;
    for (int i = 0; i < abs(steps); i++) a = step(a, dir, now);
    select(a, now);
  }
  void onPress() override {
    if (findHex(s_selHex)) UI::go(ScreenId::AircraftInfo);
  }
  bool timesOut() const override { return false; }
  bool showsAircraft() const override { return true; }

  void draw(LGFX_Sprite& fb, uint32_t now) override {
    RadarView::draw(fb, now, g_set.layer);
    const Theme& t = Themes::cur();

    Aircraft* a = findHex(s_selHex);
    if (!selectable(a, now)) {  // selection vanished (landed, out of range, filtered): next nearest
      a = nearest(now);
      select(a, now);
    }
    if (!a) {
      _haveRing = false;
      G::textBox(fb, "No aircraft in view", CX, CY - 10, &fonts::Font2, G::c(t.text), G::c(t.panel),
                 G::c(t.ring), 10, 5);
      fb.setFont(&fonts::Font2);
      fb.setTextDatum(middle_center);
      fb.setTextColor(G::c(t.dim));
      fb.drawString("Try a wider range", CX, CY + 16);
      return;
    }

    float x, y;
    RadarView::project(a->distNm, a->brg, x, y);
    bool emerg = a->isEmergency();
    uint16_t rc = G::c(emerg ? t.emergency : t.highlight);

    // gliding ring with a short fading comet tail
    float k = _anim ? (now - _animStart) / (float)GLIDE_MS : 1.0f;
    if (k >= 1.0f) _anim = false;
    auto at = [&](float kk, float& px, float& py) {
      float e = G::ease(kk);
      px = _fromX + (x - _fromX) * e;
      py = _fromY + (y - _fromY) * e;
    };
    if (_anim) {
      for (int g = 5; g >= 1; g--) {
        float kk = k - g * 0.07f;
        if (kk <= 0) continue;
        float gx, gy;
        at(kk, gx, gy);
        fb.drawCircle(gx, gy, 11 - g, G::cm(t.bg, emerg ? t.emergency : t.highlight, 0.65f - g * 0.11f));
      }
      at(k, _ringX, _ringY);
    } else {
      _ringX = x;
      _ringY = y;
    }
    _haveRing = true;
    fb.drawCircle(_ringX, _ringY, 11, rc);
    fb.drawCircle(_ringX, _ringY, 12, rc);

    // label once the ring has arrived
    if (!_anim) {
      char name[40];
      if (emerg) strlcpy(name, a->emergencyText(), sizeof name);
      else AcTypes::friendlyName(a->d, name, sizeof name);
      fb.setFont(&fonts::Font2);
      int w = fb.textWidth(name) + 12;
      int ly = y < CY + 30 ? y + 24 : y - 24;
      ly = constrain(ly, CY - 80, CY + 80);
      int half = G::halfChord(abs(ly - CY) + 9) - w / 2 - 4;
      int lx = half > 0 ? constrain((int)x, CX - half, CX + half) : CX;
      G::textBox(fb, name, lx, ly, &fonts::Font2, G::c(emerg ? t.emergency : t.text), G::c(t.panel), rc, 6, 2);
    }

    // "3 / 12" at the top
    int idx = 0, n = selectableCount(now, &idx, a);
    char cnt[16];
    snprintf(cnt, sizeof cnt, "%d / %d", idx + 1, n);
    fb.setFont(&fonts::Font0);
    fb.setTextDatum(middle_center);
    fb.setTextColor(G::c(t.dim));
    fb.drawString(cnt, CX, CY - 78);
  }
};

// =====================================================================================
// INFO VIEW
// =====================================================================================
class AircraftInfoScreen : public Screen {
  float _scroll = 0;
  int _target = 0, _rows = 0;
  uint32_t _last = 0;
  char _lastName[40] = "";
  static constexpr int WIN_TOP = CY - 30, WIN_BOT = CY + 74, ROW_H = 20;

  struct Row { String label, value; int8_t arrow; };

  void buildRows(const Aircraft& a, uint32_t now, std::vector<Row>& rows) {
    const AcReport& d = a.d;
    // route
    String route = "-";
    if (d.flight[0]) {
      const char* txt = nullptr;
      bool plaus = false;
      switch (Feed::route(d.flight, a.lat, a.lon, &txt, &plaus)) {
        case Feed::ROUTE_PENDING: route = "looking up..."; break;
        case Feed::ROUTE_FOUND:
          route = txt;
          route.replace("-", " > ");
          if (!plaus) route += " ?";
          break;
        case Feed::ROUTE_FAILED: route = "unavailable"; break;
        default: route = "unknown"; break;
      }
    }
    rows.push_back({"Route", route, 0});
    String alt = d.ground ? String("on ground") : d.hasAlt ? Units::alt(d.alt) : String("-");
    int8_t arrow = 0;
    if (!d.ground && d.hasBaroRate) arrow = d.baroRate > 250 ? 1 : d.baroRate < -250 ? -1 : 0;
    rows.push_back({"Altitude", alt, arrow});
    rows.push_back({"Speed", isnan(d.gs) ? String("-") : Units::speed(d.gs), 0});
    rows.push_back({"Heading", isnan(d.track) ? String("-") : compass(d.track), 0});
    rows.push_back({"Distance", Units::dist(a.distNm), 0});
    rows.push_back({"Direction", compass(a.brg), 0});
    rows.push_back({"", "", 0});  // gap before the details
    rows.push_back({"Registration", d.reg[0] ? d.reg : "-", 0});
    rows.push_back({"Type code", d.type[0] ? d.type : "-", 0});
    rows.push_back({"Hex", d.hex, 0});
    rows.push_back({"Operator", d.op[0] ? d.op : "-", 0});
    rows.push_back({"Year", d.year ? String(d.year) : String("-"), 0});
    rows.push_back({"Squawk", d.squawk[0] ? d.squawk : "-", 0});
    String vr = "-";
    if (d.hasBaroRate) vr = (d.baroRate > 0 ? "+" : "") + Units::alt(d.baroRate) + "/min";
    rows.push_back({"Climb rate", vr, 0});
    rows.push_back({"Category", String(AcTypes::categoryName(d.cat)), 0});
    float age = d.seenPos + (now - a.repMs) / 1000.0f;
    rows.push_back({"Data age", String((int)age) + " s", 0});
  }

 public:
  void enter() override { _scroll = 0; _target = 0; _last = millis(); }
  void onRotate(int steps) override { _target = constrain(_target + steps, 0, max(0, _rows - 4)); }
  void onPress() override { UI::go(ScreenId::Aircraft); }
  bool timesOut() const override { return false; }

  void draw(LGFX_Sprite& fb, uint32_t now) override {
    const Theme& t = Themes::cur();
    Aircraft* a = findHex(s_selHex);
    if (!a) {
      UI::toast("Lost contact");
      UI::go(ScreenId::Aircraft);
      screenFor(ScreenId::Aircraft)->draw(fb, now);
      return;
    }
    float dt = (now - _last) / 1000.0f;
    _last = now;
    _scroll += (_target - _scroll) * min(1.0f, dt * 12);

    fb.fillScreen(G::c(t.bg));
    fb.drawCircle(CX, CY, 117, G::cm(t.bg, t.ring, 0.6f));

    // header: friendly name, then callsign (or the emergency, in red)
    char name[40];
    AcTypes::friendlyName(a->d, name, sizeof name);
    fb.setTextDatum(middle_center);
    fb.setFont(&fonts::FreeSansBold9pt7b);
    int maxW = 2 * G::halfChord(66 + 8) - 12;
    if (fb.textWidth(name) > maxW) fb.setFont(&fonts::FreeSans9pt7b);
    if (fb.textWidth(name) > maxW) fb.setFont(&fonts::Font2);
    fb.setTextColor(G::c(t.text));
    fb.drawString(name, CX, CY - 64);
    fb.setFont(&fonts::Font2);
    if (a->isEmergency()) {
      fb.setTextColor(G::c(t.emergency));
      fb.drawString(String(a->emergencyText()) + "  " + a->d.squawk, CX, CY - 44);
    } else {
      fb.setTextColor(G::c(t.highlight));
      fb.drawString(a->d.flight[0] ? a->d.flight : (a->d.reg[0] ? a->d.reg : a->d.hex), CX, CY - 44);
    }
    fb.drawFastHLine(CX - 50, CY - 34, 100, G::cm(t.bg, t.ring, 0.8f));

    std::vector<Row> rows;
    rows.reserve(18);
    buildRows(*a, now, rows);
    _rows = rows.size();

    fb.setClipRect(0, WIN_TOP, SCREEN_W, WIN_BOT - WIN_TOP);
    for (int i = 0; i < _rows; i++) {
      int y = WIN_TOP + 10 + lroundf((i - _scroll) * ROW_H);
      if (y < WIN_TOP - ROW_H || y > WIN_BOT + ROW_H) continue;
      const Row& r = rows[i];
      if (!r.label.length()) {  // divider
        fb.drawFastHLine(CX - 30, y, 60, G::cm(t.bg, t.ring, 0.6f));
        continue;
      }
      int half = G::halfChord(abs(y - CY) + 8) - 8;
      if (half < 40) continue;
      fb.setFont(&fonts::Font2);
      fb.setTextDatum(middle_left);
      fb.setTextColor(G::c(t.dim));
      fb.drawString(r.label, CX - half, y);
      int lw = fb.textWidth(r.label) + 8;
      String v = r.value;
      int room = 2 * half - lw - (r.arrow ? 10 : 0);
      while (v.length() > 1 && fb.textWidth(v) > room) v.remove(v.length() - 1);
      if (v.length() < r.value.length() && v.length() > 2) { v.remove(v.length() - 1); v += "."; }
      fb.setTextDatum(middle_right);
      fb.setTextColor(G::c(t.text));
      fb.drawString(v, CX + half, y);
      if (r.arrow) {  // climb / descent arrow left of the value
        int ax = CX + half - fb.textWidth(v) - 7;
        G::triangle(fb, ax, y, r.arrow > 0 ? 0 : 180, 5, G::c(t.highlight));
      }
    }
    fb.clearClipRect();

    // "more below" hint
    if (_target < _rows - 4) {
      int ay = WIN_BOT + 8;
      fb.fillTriangle(CX - 5, ay - 2, CX + 5, ay - 2, CX, ay + 3, G::cm(t.bg, t.dim, 0.8f));
    }
  }
};

static AircraftScreen s_browse;
static AircraftInfoScreen s_info;

Screen* aircraftScreenFor(ScreenId id) {
  switch (id) {
    case ScreenId::Aircraft: return &s_browse;
    case ScreenId::AircraftInfo: return &s_info;
    default: return nullptr;
  }
}
