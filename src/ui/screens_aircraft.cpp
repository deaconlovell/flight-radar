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
#include "silhouette.h"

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
// INFO VIEW: picture page -> photo link (QR) page -> details page. The knob moves between
// them and scrolls the details; a short press goes back to browsing.
// =====================================================================================
class AircraftInfoScreen : public Screen {
  enum Page : uint8_t { PICTURE, LINK, DETAILS };
  int _page = PICTURE;
  float _pagePos = 0;
  float _scroll = 0;
  int _target = 0, _rows = 0;
  uint32_t _last = 0;
  bool _hasPhoto = false;
  LGFX_Sprite _photo, _qr;
  char _photoHex[8] = "", _qrFor[8] = "";
  static constexpr int PAGE_H = 220;
  static constexpr int WIN_TOP = CY - 30, WIN_BOT = CY + 74, ROW_H = 20, PIC_W = 150, PIC_H = 100;

  struct Row { String label, value; int8_t arrow; };

  void freeImages() {
    _photo.deleteSprite();
    _qr.deleteSprite();
    _photoHex[0] = _qrFor[0] = 0;
    Feed::releasePhoto();
  }

  void buildRows(const Aircraft& a, uint32_t now, std::vector<Row>& rows) {
    const AcReport& d = a.d;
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
    rows.push_back({"", "", 0});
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

  static void fitText(LGFX_Sprite& fb, const String& s, int y, int maxW) {
    String v = s;
    while (v.length() > 1 && fb.textWidth(v) > maxW) v.remove(v.length() - 1);
    if (v.length() < s.length() && v.length() > 2) { v.remove(v.length() - 1); v += "."; }
    fb.drawString(v, CX, y);
  }

  void hint(LGFX_Sprite& fb, const Theme& t, int y, const char* txt) {
    fb.setFont(&fonts::Font0);
    fb.setTextDatum(middle_center);
    fb.setTextColor(G::cm(t.bg, t.dim, 0.9f));
    fb.drawString(txt, CX, y);
    fb.fillTriangle(CX - 4, y + 6, CX + 4, y + 6, CX, y + 10, G::cm(t.bg, t.dim, 0.8f));
  }

  void drawPicture(LGFX_Sprite& fb, const Theme& t, const Aircraft& a, int dy, uint32_t now) {
    char name[40];
    AcTypes::friendlyName(a.d, name, sizeof name);
    bool emerg = a.isEmergency();
    fb.setTextDatum(middle_center);
    fb.setFont(&fonts::FreeSansBold9pt7b);
    int maxW = 2 * G::halfChord(72) - 12;
    const char* top = emerg ? a.emergencyText() : name;
    if (fb.textWidth(top) > maxW) fb.setFont(&fonts::Font2);
    fb.setTextColor(G::c(emerg ? t.emergency : t.text));
    fitText(fb, top, CY - 70 + dy, maxW);

    Feed::PhotoInfo info{};
    uint8_t st = Feed::photo(a.d.hex, &info);
    if (st == Feed::PHOTO_READY && strcmp(_photoHex, a.d.hex) != 0) {  // decode once, keep while shown
      float sc = min(PIC_W / (float)max<uint16_t>(info.w, 1), PIC_H / (float)max<uint16_t>(info.h, 1));
      int w = lroundf(info.w * sc), h = lroundf(info.h * sc);
      _photo.deleteSprite();
      _photo.setPsram(true);
      _photo.setColorDepth(16);
      if (_photo.createSprite(w, h)) {
        _photo.fillSprite(G::c(t.panel));
        if (!_photo.drawJpg(info.jpg, info.len, 0, 0, w, h, 0, 0, sc, sc)) {  // e.g. progressive JPEG
          Serial.printf("[photo] %s: can't decode this JPEG\n", a.d.hex);
          _photo.deleteSprite();
        }
      }
      strlcpy(_photoHex, a.d.hex, sizeof _photoHex);  // decoded (or failed) once: don't retry every frame
    }
    _hasPhoto = st == Feed::PHOTO_READY && _photo.getBuffer() && !strcmp(_photoHex, a.d.hex);
    if (st == Feed::PHOTO_READY && !_hasPhoto) st = Feed::PHOTO_FAILED;  // show the silhouette instead

    int pcy = CY - 8 + dy;
    if (_hasPhoto) {
      int w = _photo.width(), h = _photo.height();
      _photo.pushSprite(&fb, CX - w / 2, pcy - h / 2);
      fb.drawRoundRect(CX - w / 2 - 1, pcy - h / 2 - 1, w + 2, h + 2, 3, G::c(t.ring));
      fb.setFont(&fonts::Font2);
      fb.setTextDatum(middle_center);
      fb.setTextColor(G::c(t.dim));
      fitText(fb, String("Photo: ") + info.by, CY + 54 + dy, 2 * G::halfChord(54 + 8) - 10);
      hint(fb, t, CY + 70 + dy, "turn for photo link");
    } else {
      fb.fillRoundRect(CX - PIC_W / 2, pcy - 42, PIC_W, 84, 10, G::c(t.panel));
      Silhouette::Family fam = Silhouette::familyOf(a.d);
      Silhouette::draw(fb, fam, CX, pcy + 4, 118, G::c(emerg ? t.emergency : t.highlight), G::c(t.panel));
      fb.setFont(&fonts::Font2);
      fb.setTextDatum(middle_center);
      fb.setTextColor(G::c(t.dim));
      const char* msg = st == Feed::PHOTO_PENDING || st == Feed::PHOTO_LOADING ? "Loading photo..."
                        : st == Feed::PHOTO_FAILED                              ? "Photo unavailable"
                                                                                : Silhouette::familyName(fam);
      if (st == Feed::PHOTO_PENDING || st == Feed::PHOTO_LOADING) {  // gentle pulse while loading
        float p = 0.55f + 0.45f * sinf(now * (TWO_PI / 1400.0f));
        fb.setTextColor(G::cm(t.bg, t.dim, p));
      }
      fb.drawString(msg, CX, CY + 50 + dy);
      hint(fb, t, CY + 70 + dy, "turn for details");
    }
  }

  void drawLink(LGFX_Sprite& fb, const Theme& t, const Aircraft& a, int dy) {
    Feed::PhotoInfo info{};
    if (Feed::photo(a.d.hex, &info) != Feed::PHOTO_READY) return;
    if (strcmp(_qrFor, a.d.hex) != 0) {
      _qr.deleteSprite();
      _qr.setPsram(true);
      _qr.setColorDepth(16);
      if (_qr.createSprite(112, 112)) {
        _qr.fillSprite(TFT_WHITE);
        _qr.qrcode(info.link, 0, 0, 112, 1, false);  // the photo page, unchanged from the API
        strlcpy(_qrFor, a.d.hex, sizeof _qrFor);
      }
    }
    fb.setTextDatum(middle_center);
    fb.setFont(&fonts::FreeSansBold9pt7b);
    fb.setTextColor(G::c(t.text));
    fb.drawString("Full photo", CX, CY - 72 + dy);
    int qy = CY - 6 + dy;
    fb.fillRoundRect(CX - 62, qy - 62, 124, 124, 8, TFT_WHITE);
    if (_qr.getBuffer()) _qr.pushSprite(&fb, CX - 56, qy - 56);
    fb.setFont(&fonts::Font2);
    fb.setTextColor(G::c(t.dim));
    fb.drawString("Scan to open it", CX, CY + 66 + dy);
    fb.setFont(&fonts::Font0);
    fitText(fb, String("by ") + info.by + " - planespotters.net", CY + 82 + dy, 2 * G::halfChord(86) - 8);
  }

  void drawDetails(LGFX_Sprite& fb, const Theme& t, const Aircraft& a, int dy, uint32_t now) {
    char name[40];
    AcTypes::friendlyName(a.d, name, sizeof name);
    fb.setTextDatum(middle_center);
    fb.setFont(&fonts::FreeSansBold9pt7b);
    int maxW = 2 * G::halfChord(66 + 8) - 12;
    if (fb.textWidth(name) > maxW) fb.setFont(&fonts::FreeSans9pt7b);
    if (fb.textWidth(name) > maxW) fb.setFont(&fonts::Font2);
    fb.setTextColor(G::c(t.text));
    fitText(fb, name, CY - 64 + dy, maxW);
    fb.setFont(&fonts::Font2);
    if (a.isEmergency()) {
      fb.setTextColor(G::c(t.emergency));
      fb.drawString(String(a.emergencyText()) + "  " + a.d.squawk, CX, CY - 44 + dy);
    } else {
      fb.setTextColor(G::c(t.highlight));
      fb.drawString(a.d.flight[0] ? a.d.flight : (a.d.reg[0] ? a.d.reg : a.d.hex), CX, CY - 44 + dy);
    }
    fb.drawFastHLine(CX - 50, CY - 34 + dy, 100, G::cm(t.bg, t.ring, 0.8f));

    std::vector<Row> rows;
    rows.reserve(18);
    buildRows(a, now, rows);
    _rows = rows.size();

    int top = max(0, WIN_TOP + dy), bot = min(SCREEN_H, WIN_BOT + dy);
    if (bot <= top) return;
    fb.setClipRect(0, top, SCREEN_W, bot - top);
    for (int i = 0; i < _rows; i++) {
      int y = WIN_TOP + 10 + lroundf((i - _scroll) * ROW_H) + dy;
      if (y < top - ROW_H || y > bot + ROW_H) continue;
      const Row& r = rows[i];
      if (!r.label.length()) {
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
      if (r.arrow) {
        int ax = CX + half - fb.textWidth(v) - 7;
        G::triangle(fb, ax, y, r.arrow > 0 ? 0 : 180, 5, G::c(t.highlight));
      }
    }
    fb.clearClipRect();
    if (_target < _rows - 4) {
      int ay = WIN_BOT + 8 + dy;
      fb.fillTriangle(CX - 5, ay - 2, CX + 5, ay - 2, CX, ay + 3, G::cm(t.bg, t.dim, 0.8f));
    }
  }

  int pageIndex(int page) const { return page == DETAILS && !_hasPhoto ? 1 : page; }  // LINK skipped without a photo

 public:
  void enter() override {
    _page = PICTURE;
    _pagePos = 0;
    _scroll = 0;
    _target = 0;
    _hasPhoto = false;
    _last = millis();
    if (Aircraft* a = findHex(s_selHex)) {  // start both lookups straight away
      Feed::photo(a->d.hex, nullptr);
      if (a->d.flight[0]) Feed::route(a->d.flight, a->lat, a->lon, nullptr, nullptr);
    }
  }
  void leave() override { freeImages(); }
  void onRotate(int steps) override {
    for (int i = 0; i < abs(steps); i++) {
      if (steps > 0) {
        if (_page == PICTURE) _page = _hasPhoto ? LINK : DETAILS;
        else if (_page == LINK) _page = DETAILS;
        else _target = min(_target + 1, max(0, _rows - 4));
      } else {
        if (_page == DETAILS && _target > 0) _target--;
        else if (_page == DETAILS) _page = _hasPhoto ? LINK : PICTURE;
        else if (_page == LINK) _page = PICTURE;
      }
    }
  }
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
    float k = min(1.0f, dt * 12);
    _scroll += (_target - _scroll) * k;
    if (_page == LINK && !_hasPhoto) _page = DETAILS;  // photo went away
    _pagePos += (pageIndex(_page) - _pagePos) * k;

    fb.fillScreen(G::c(t.bg));
    fb.drawCircle(CX, CY, 117, G::cm(t.bg, t.ring, 0.6f));
    // pages stacked vertically; only the ones near the screen are drawn
    int idx = 0;
    for (int p = PICTURE; p <= DETAILS; p++) {
      if (p == LINK && !_hasPhoto) continue;
      int dy = lroundf((idx - _pagePos) * PAGE_H);
      if (abs(dy) < PAGE_H) {
        if (p == PICTURE) drawPicture(fb, t, *a, dy, now);
        else if (p == LINK) drawLink(fb, t, *a, dy);
        else drawDetails(fb, t, *a, dy, now);
      }
      idx++;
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
