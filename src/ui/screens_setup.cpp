// Setup & dialog screens (welcome QR, Wi-Fi status, choices, facing, QR pages) and the Flow
// controller that walks a non-technical user through first-time setup.
#include <functional>
#include <vector>
#include "ui.h"
#include "flow.h"
#include "gfx_util.h"
#include "radar_view.h"
#include "map/mapdata.h"
#include "theme.h"
#include "radar_view.h"
#include "settings/settings.h"
#include "net/net.h"
#include "net/worker.h"
#include "net/feed.h"
#include "web/web.h"
#include "model/aircraft.h"
#include "sim/simulator.h"

static constexpr int CX = SCREEN_CX, CY = SCREEN_CY;

// =====================================================================================
// drawing helpers
// =====================================================================================
static void plainBg(LGFX_Sprite& fb, const Theme& t) {
  fb.fillScreen(G::c(t.bg));
  fb.drawCircle(CX, CY, 117, G::cm(t.bg, t.ring, 0.6f));
}

// Centred, word-wrapped text that respects the round safe area. Returns the next free y.
static int wrap(LGFX_Sprite& fb, const String& text, int y, int lineH, uint16_t col, int maxLines = 4) {
  fb.setTextColor(col);
  fb.setTextDatum(middle_center);
  int i = 0, n = text.length(), lines = 0;
  while (i < n && lines < maxLines) {
    int maxW = 2 * G::halfChord(abs(y - CY) + lineH / 2) - 14;
    int lineEnd = i, j = i;
    while (j <= n) {
      int k = text.indexOf(' ', j);
      if (k < 0) k = n;
      if (fb.textWidth(text.substring(i, k)) > maxW && lineEnd > i) break;
      lineEnd = k;
      j = k + 1;
      if (k >= n) break;
    }
    String line = text.substring(i, lineEnd);
    if (lines == maxLines - 1 && lineEnd < n) line = text.substring(i);  // last line: scroll the rest
    G::marquee(fb, line, CX - maxW / 2, y, maxW);
    y += lineH;
    lines++;
    i = lineEnd + 1;
  }
  return y;
}

// QR codes are encoded once into a small cached sprite (encoding every frame cost ~15 ms).
static void qr(LGFX_Sprite& fb, const String& text, int cx, int cy, int w) {
  static LGFX_Sprite cache;
  static String cachedText;
  static int cachedW = 0;
  int b = w + 12;
  if (text != cachedText || w != cachedW || !cache.getBuffer()) {
    cache.deleteSprite();
    cache.setPsram(true);
    cache.setColorDepth(16);
    if (cache.createSprite(w, w)) {
      cache.fillSprite(TFT_WHITE);
      cache.qrcode(text.c_str(), 0, 0, w, 1, false);
      cachedText = text;
      cachedW = w;
    }
  }
  fb.fillRoundRect(cx - b / 2, cy - b / 2, b, b, 8, TFT_WHITE);
  if (cache.getBuffer()) cache.pushSprite(&fb, cx - w / 2, cy - w / 2);
  else fb.qrcode(text.c_str(), cx - w / 2, cy - w / 2, w, 1, false);
}

static void spinner(LGFX_Sprite& fb, int cx, int cy, int r, uint32_t now, uint16_t col, uint16_t dim) {
  fb.drawCircle(cx, cy, r, dim);
  fb.drawCircle(cx, cy, r - 1, dim);
  float a = (now % 1200) * 360.0f / 1200 - 90;
  fb.fillArc(cx, cy, r, r - 3, a, a + 70, col);
}

// Titles shrink to a smaller font rather than spill past the round edge.
static void title(LGFX_Sprite& fb, const char* s, int y, uint16_t col) {
  int maxW = 2 * G::halfChord(abs(y - CY) + 8) - 16;
  fb.setFont(&fonts::FreeSansBold9pt7b);
  if (fb.textWidth(s) > maxW) fb.setFont(&fonts::FreeSans9pt7b);
  if (fb.textWidth(s) > maxW) fb.setFont(&fonts::Font2);
  fb.setTextDatum(middle_center);
  fb.setTextColor(col);
  G::marquee(fb, s, CX - maxW / 2, y, maxW);
}

static constexpr int TITLE_Y = CY - 58;  // lowest point of the dome's clear area used for titles

static String compass(int deg) {
  static const char* P[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return String(P[((deg + 22) % 360) / 45]) + "  " + String(deg);
}

static String webUrl() { return "http://" + Net::ip() + "/"; }

// =====================================================================================
// WELCOME: QR to join the setup Wi-Fi (page 0) / QR of the setup page (page 1)
// =====================================================================================
class WelcomeScreen : public Screen {
  uint8_t _page = 0;
  int _lastClients = 0;

 public:
  void enter() override { _page = 0; _lastClients = 0; }
  void onRotate(int) override { _page ^= 1; }
  void onPress() override { _page ^= 1; }
  bool timesOut() const override { return false; }

  void draw(LGFX_Sprite& fb, uint32_t now) override {
    const Theme& t = Themes::cur();
    plainBg(fb, t);
    // As soon as a phone joins, show step 2 (the setup page address) in case the phone
    // doesn't pop the page up by itself.
    int clients = Net::portalClients();
    if (clients > _lastClients) _page = 1;
    _lastClients = clients;
    bool phone = clients > 0;
    fb.setFont(&fonts::Font2);
    if (_page == 0) {
      title(fb, "Welcome!", CY - 62, G::c(t.text));
      qr(fb, "WIFI:T:nopass;S:" AP_SSID ";;", CX, CY - 2, 78);
      fb.setFont(&fonts::Font2);
      fb.setTextColor(G::c(t.dim));
      fb.drawString("1. Scan, or join Wi-Fi:", CX, CY + 54);
      fb.setTextColor(G::c(t.text));
      fb.drawString(AP_SSID, CX, CY + 70);
    } else {
      title(fb, phone ? "Phone joined!" : "Then open:", CY - 62, G::c(phone ? t.highlight : t.text));
      String url = "http://" + Net::apIp() + "/";
      qr(fb, url, CX, CY - 2, 78);
      fb.setFont(&fonts::Font2);
      fb.setTextColor(G::c(t.dim));
      fb.drawString(phone ? "2. No page? Scan, or open:" : "2. Scan, or open:", CX, CY + 54);
      fb.setTextColor(G::c(t.text));
      fb.drawString(Net::apIp(), CX, CY + 70);
    }
    for (int i = 0; i < 2; i++)
      fb.fillCircle(CX - 6 + i * 12, CY + 86, i == _page ? 3 : 2, G::c(i == _page ? t.highlight : t.ring));
  }
};

// =====================================================================================
// WI-FI STATUS: connecting / failed / lost
// =====================================================================================
class WifiStatusScreen : public Screen {
 public:
  bool dismissed = false;
  void enter() override { dismissed = false; }
  bool timesOut() const override { return false; }
  void onPress() override {
    switch (Net::state()) {
      case Net::State::Failed: UI::go(ScreenId::Welcome); break;
      case Net::State::Lost: dismissed = true; UI::go(ScreenId::Radar); break;
      default: break;
    }
  }
  void draw(LGFX_Sprite& fb, uint32_t now) override {
    const Theme& t = Themes::cur();
    plainBg(fb, t);
    fb.setFont(&fonts::Font2);
    String ssid = Net::ssid();
    switch (Net::state()) {
      case Net::State::Failed:
        title(fb, "Couldn't connect", TITLE_Y, G::c(t.highlight));
        fb.setFont(&fonts::Font2);
        wrap(fb, "to " + ssid, CY - 36, 16, G::c(t.text), 1);
        wrap(fb, String(Net::failReason()) + ".", CY - 14, 16, G::c(t.text), 3);
        wrap(fb, "Try again on your phone. Press for help.", CY + 42, 16, G::c(t.dim), 2);
        break;
      case Net::State::Lost:
        title(fb, "Wi-Fi lost", TITLE_Y, G::c(t.highlight));
        fb.setFont(&fonts::Font2);
        wrap(fb, "Can't reach " + ssid + ". Still trying.", CY - 34, 16, G::c(t.text), 2);
        wrap(fb, "To change Wi-Fi, join " AP_SSID " on your phone.", CY + 4, 16, G::c(t.dim), 3);
        wrap(fb, "Press to hide", CY + 62, 16, G::c(t.dim), 1);
        break;
      case Net::State::Connected:
        title(fb, "Connected!", CY - 10, G::c(t.text));
        break;
      default:
        fb.setTextColor(G::c(t.dim));
        fb.drawString("Connecting to", CX, CY - 56);
        fb.setFont(&fonts::FreeSansBold9pt7b);
        fb.setTextColor(G::c(t.text));
        G::marquee(fb, ssid, CX - 75, CY - 36, 150);
        spinner(fb, CX, CY + 10, 20, now, G::c(t.highlight), G::c(t.ring));
        fb.setFont(&fonts::Font2);
        wrap(fb, "This takes a few seconds", CY + 50, 16, G::c(t.dim), 1);
        break;
    }
  }
};

// =====================================================================================
// CHOICE: title + description + wheel of options (wizard steps, confirmations)
// =====================================================================================
class ChoiceScreen : public Screen {
  String _title, _desc;
  std::vector<String> _opts;
  std::function<void(int)> _onChoose;
  int _sel = 0;
  float _pos = 0;
  bool _busy = false, _timesOut = false;
  uint32_t _last = 0;

 public:
  void set(const String& title, const String& desc, std::vector<String> opts, int sel,
           std::function<void(int)> onChoose, bool timesOut = false) {
    _title = title; _desc = desc; _opts = std::move(opts); _onChoose = onChoose;
    _sel = constrain(sel, 0, max(0, (int)_opts.size() - 1));
    _pos = _sel; _busy = false; _timesOut = timesOut;
  }
  void busy(const String& title, const String& desc) {
    _title = title; _desc = desc; _opts.clear(); _onChoose = nullptr; _busy = true; _timesOut = false;
  }
  void enter() override { _last = millis(); }
  bool timesOut() const override { return _timesOut; }
  void onRotate(int s) override {
    if (_opts.empty()) return;
    _sel = constrain(_sel + s, 0, (int)_opts.size() - 1);
  }
  void onPress() override {
    if (_busy || _opts.empty() || !_onChoose) return;
    auto fn = _onChoose;  // the handler may call set() again
    fn(_sel);
  }
  void draw(LGFX_Sprite& fb, uint32_t now) override {
    float dt = (now - _last) / 1000.0f;
    _last = now;
    _pos += (_sel - _pos) * min(1.0f, dt * 14);
    const Theme& t = Themes::cur();
    plainBg(fb, t);
    title(fb, _title.c_str(), TITLE_Y, G::c(t.text));
    fb.setFont(&fonts::Font2);
    int y = _desc.length() ? wrap(fb, _desc, CY - 38, 16, G::c(t.dim), 3) : CY - 40;
    if (_busy) {
      spinner(fb, CX, max(y + 30, CY + 20), 18, now, G::c(t.highlight), G::c(t.ring));
      return;
    }
    const int rowH = 28, lineH = 18;
    int top = y - 2, centre = max(top + 14, CY + 18);
    fb.setFont(&fonts::FreeSans9pt7b);
    fb.setTextDatum(middle_center);
    // The selected option is shown in full (wrapped onto up to 3 lines); the rest stay one line.
    int maxLines = constrain((CY + 84 - centre) / lineH, 1, 3);
    int selHalf = G::halfChord(abs(centre - CY) + maxLines * lineH / 2 + 4) - 6;
    std::vector<String> lines = wrapLines(fb, _opts[_sel], selHalf * 2 - 16, maxLines);
    int selH = max(26, (int)lines.size() * lineH + 8);
    int extra = (selH - 26) / 2;  // push neighbours away from a tall selected card
    for (int i = 0; i < (int)_opts.size(); i++) {
      bool sel = i == _sel;
      int ry = centre + lroundf((i - _pos) * rowH) + (i > _sel ? extra : i < _sel ? -extra : 0);
      if (ry < top + 10 || ry > CY + 84 + (sel ? selH : 0)) continue;
      if (sel) {
        int h = selH;
        int half = min(selHalf, G::halfChord(abs(ry - CY) + h / 2) - 6);
        if (half < 30) continue;
        fb.fillRoundRect(CX - half, ry - h / 2, half * 2, h, 8, G::c(t.panel));
        fb.drawRoundRect(CX - half, ry - h / 2, half * 2, h, 8, G::c(t.highlight));
        fb.setTextColor(G::c(t.text));
        int ly = ry - ((int)lines.size() - 1) * lineH / 2;
        for (auto& l : lines) { G::marquee(fb, l, CX - half + 6, ly, half * 2 - 12); ly += lineH; }
      } else {
        int half = G::halfChord(abs(ry - CY) + 12) - 6;
        if (half < 30) continue;
        fb.setTextColor(G::cm(t.bg, t.text, 0.55f));
        G::marquee(fb, _opts[i], CX - half + 7, ry, half * 2 - 14);
      }
    }
  }

 private:
  // Word-wrap (also breaking after commas) to at most maxLines lines of maxW pixels.
  static std::vector<String> wrapLines(LGFX_Sprite& fb, const String& text, int maxW, int maxLines) {
    std::vector<String> out;
    String line;
    int i = 0, n = text.length();
    while (i < n) {
      int k = text.indexOf(' ', i);
      if (k < 0) k = n;
      String word = text.substring(i, k);
      String test = line.length() ? line + " " + word : word;
      if (fb.textWidth(test) > maxW && line.length()) {
        out.push_back(line);
        line = word;
      } else {
        line = test;
      }
      i = k + 1;
    }
    if (line.length()) out.push_back(line);
    if ((int)out.size() > maxLines) {
      String rest;
      for (int j = maxLines - 1; j < (int)out.size(); j++) rest += (rest.length() ? " " : "") + out[j];
      out.resize(maxLines);
      out[maxLines - 1] = rest;  // the last line scrolls
    }
    return out;
  }
};

// =====================================================================================
// FACING: help card, then a compass rose turned with the knob
// =====================================================================================
// Help text in a fixed-width column inside the clear area; the knob scrolls it.
class FacingHelpScreen : public Screen {
  static constexpr int WIN_TOP = CY - 42, WIN_BOT = CY + 50, COL_W = 140, LINE_H = 17;
  std::vector<String> _lines;
  std::vector<bool> _dimLine;
  float _scroll = 0, _target = 0;
  uint32_t _last = 0;

  void layout(LGFX_Sprite& fb) {
    _lines.clear();
    _dimLine.clear();
    static const char* paras[] = {
        "Stand in front of the radar, looking at its screen.",
        "On the next screen, turn the knob until the arrow points the way you are facing.",
        "Like holding up a map that matches the view out of the window.",
        "Not sure? Just press twice. North stays up.",
    };
    fb.setFont(&fonts::Font2);
    for (int p = 0; p < 4; p++) {
      String text = paras[p], line;
      int i = 0;
      while (i <= (int)text.length()) {
        int k = text.indexOf(' ', i);
        if (k < 0) k = text.length();
        String word = text.substring(i, k);
        String test = line.length() ? line + " " + word : word;
        if (fb.textWidth(test) > COL_W && line.length()) {
          _lines.push_back(line);
          _dimLine.push_back(p == 3);
          line = word;
        } else {
          line = test;
        }
        i = k + 1;
      }
      if (line.length()) { _lines.push_back(line); _dimLine.push_back(p == 3); }
      if (p < 3) { _lines.push_back(""); _dimLine.push_back(false); }  // paragraph gap
    }
  }
  float maxScroll() const {
    return max(0.0f, (float)_lines.size() * LINE_H - (WIN_BOT - WIN_TOP) + 4);
  }

 public:
  void enter() override { _scroll = _target = 0; _lines.clear(); _last = millis(); }
  bool timesOut() const override { return !Flow::inWizard(); }
  void onRotate(int s) override { _target = constrain(_target + s * LINE_H * 2.0f, 0.0f, maxScroll()); }
  void onPress() override { UI::go(ScreenId::Facing); }
  void draw(LGFX_Sprite& fb, uint32_t now) override {
    if (_lines.empty()) layout(fb);
    float dt = (now - _last) / 1000.0f;
    _last = now;
    _scroll += (_target - _scroll) * min(1.0f, dt * 12);
    const Theme& t = Themes::cur();
    plainBg(fb, t);
    title(fb, "Facing direction", TITLE_Y, G::c(t.highlight));

    fb.setClipRect(0, WIN_TOP, SCREEN_W, WIN_BOT - WIN_TOP);
    fb.setFont(&fonts::Font2);
    fb.setTextDatum(middle_center);
    for (size_t i = 0; i < _lines.size(); i++) {
      int y = WIN_TOP + 8 + i * LINE_H - lroundf(_scroll);
      if (y < WIN_TOP - LINE_H || y > WIN_BOT + LINE_H) continue;
      fb.setTextColor(G::c(_dimLine[i] ? t.dim : t.text));
      fb.drawString(_lines[i], CX, y);
    }
    fb.clearClipRect();

    // scroll hint: fade arrows when there is more text above / below
    uint16_t hc = G::c(t.ring);
    if (_scroll > 2) fb.fillTriangle(CX + 78, WIN_TOP + 4, CX + 73, WIN_TOP + 11, CX + 83, WIN_TOP + 11, hc);
    if (_scroll < maxScroll() - 2)
      fb.fillTriangle(CX + 78, WIN_BOT - 2, CX + 73, WIN_BOT - 9, CX + 83, WIN_BOT - 9, hc);

    G::textBox(fb, "Press to start", CX, CY + 68, &fonts::Font2, G::c(t.text), G::c(t.panel),
               G::c(t.highlight), 10, 2);
  }
};

class FacingScreen : public Screen {
 public:
  bool timesOut() const override { return !Flow::inWizard(); }
  void onRotate(int s) override { g_set.facing = (g_set.facing + 360 + s * 5) % 360; }
  void onPress() override { Settings::touch(); Flow::facingDone(); }
  void draw(LGFX_Sprite& fb, uint32_t now) override {
    const Theme& t = Themes::cur();
    plainBg(fb, t);
    const int R = 74;
    uint16_t ring = G::c(t.ring);
    // the map around home, turning with the knob, so it can be matched to the room
    bool map = MapData::loaded() && MapData::lineCount() > 0;
    if (map) {
      float dNm = 10;
      const MapData::Airport* ap = MapData::nearestAirport(&dNm);
      float range = constrain(ap ? dNm * 1.5f : 25.0f, 5.0f, 60.0f);  // nearest airport about 2/3 out
      float ppn = (R + 8) / range;
      RadarView::drawMap(fb, ppn, g_set.facing, false);
      fb.fillArc(CX, CY, 121, R + 9, 0, 360, G::c(t.bg));  // keep the map inside the ring
      if (ap) {
        float fa = g_set.facing * DEG_TO_RAD, k = ppn / MAP_UNITS_PER_NM;
        float ax = CX + (ap->x * cosf(fa) - ap->y * sinf(fa)) * k;
        float ay = CY - (ap->x * sinf(fa) + ap->y * cosf(fa)) * k;
        uint16_t apc = G::c(t.airport);
        fb.drawRect(ax - 3, ay - 3, 7, 7, apc);
        fb.setFont(&fonts::Font2);
        fb.setTextDatum(middle_center);
        fb.setTextColor(apc);
        fb.drawString(ap->code, ax, ay + (ay < CY ? -11 : 11));
      }
    }
    fb.drawCircle(CX, CY, R + 8, ring);
    // compass rose turns opposite to the knob so the chosen direction ends up at the top
    for (int d = 0; d < 360; d += 15) {
      float a = (d - g_set.facing) * DEG_TO_RAD;
      int len = d % 45 == 0 ? 8 : 4;
      fb.drawLine(CX + (R + 8) * sinf(a), CY - (R + 8) * cosf(a), CX + (R + 8 - len) * sinf(a),
                  CY - (R + 8 - len) * cosf(a), ring);
    }
    static const char* P[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    fb.setFont(&fonts::FreeSansBold9pt7b);
    fb.setTextDatum(middle_center);
    for (int k = 0; k < 8; k++) {
      float a = (k * 45 - g_set.facing) * DEG_TO_RAD;
      if (k % 2) fb.setFont(&fonts::Font2);
      else fb.setFont(&fonts::FreeSansBold9pt7b);
      fb.setTextColor(k == 0 ? G::c(t.highlight) : G::c(k % 2 ? t.dim : t.text));
      fb.drawString(P[k], CX + (R - 12) * sinf(a), CY - (R - 12) * cosf(a));
    }
    // fixed "ahead" arrow
    uint16_t ac = G::c(t.highlight);
    fb.fillRect(CX - 3, CY - 20, 7, 44, ac);
    fb.fillTriangle(CX, CY - 44, CX - 14, CY - 18, CX + 14, CY - 18, ac);
    G::textBox(fb, ("Ahead: " + compass(g_set.facing)).c_str(), CX, CY + 38, &fonts::FreeSansBold9pt7b,
               G::c(t.text), G::c(t.panel), G::c(t.ring), 8, 3);
    fb.setFont(&fonts::Font2);
    fb.setTextColor(G::c(t.dim));
    fb.drawString(map ? "Match the map, then press" : "Turn, then press", CX, CY + 62);
  }
};

// =====================================================================================
// QR page: finish / web settings address
// =====================================================================================
class QRScreen : public Screen {
 public:
  String title_, url, line1, line2;
  std::function<void()> onPress_;
  bool timeout = true;
  bool timesOut() const override { return timeout; }
  void onPress() override { if (onPress_) { auto f = onPress_; f(); } }
  void draw(LGFX_Sprite& fb, uint32_t) override {
    const Theme& t = Themes::cur();
    plainBg(fb, t);
    title(fb, title_.c_str(), TITLE_Y - 4, G::c(t.text));
    qr(fb, url, CX, CY - 2, 78);
    fb.setFont(&fonts::Font2);
    fb.setTextDatum(middle_center);
    fb.setTextColor(G::c(t.text));
    fb.drawString(line1, CX, CY + 54);
    fb.setTextColor(G::c(t.dim));
    fb.drawString(line2, CX, CY + 70);
  }
};

// End of setup: a calm "All set!" with one big button.
class DoneScreen : public Screen {
 public:
  std::function<void()> onPress_;
  bool timesOut() const override { return false; }
  void onPress() override { if (onPress_) { auto f = onPress_; f(); } }
  void draw(LGFX_Sprite& fb, uint32_t now) override {
    const Theme& t = Themes::cur();
    plainBg(fb, t);
    // check mark in a ring
    uint16_t hc = G::c(t.highlight);
    fb.drawCircle(CX, CY - 32, 22, hc);
    fb.drawCircle(CX, CY - 32, 21, hc);
    for (int k = -1; k <= 1; k++) {
      fb.drawLine(CX - 11, CY - 32 + k, CX - 3, CY - 24 + k, hc);
      fb.drawLine(CX - 3, CY - 24 + k, CX + 12, CY - 41 + k, hc);
    }
    fb.setFont(&fonts::FreeSansBold12pt7b);
    fb.setTextDatum(middle_center);
    fb.setTextColor(G::c(t.text));
    fb.drawString("All set!", CX, CY + 8);
    fb.setFont(&fonts::Font2);
    fb.setTextColor(G::c(t.dim));
    fb.drawString("Settings: flightradar.local", CX, CY + 32);
    // pulsing button
    float p = 0.5f + 0.5f * sinf(now * (TWO_PI / 1600.0f));
    G::textBox(fb, "Press to start", CX, CY + 62, &fonts::FreeSansBold9pt7b, G::c(t.text), G::c(t.panel),
               G::cm(t.panel, t.highlight, 0.4f + 0.6f * p), 14, 6);
  }
};

static WelcomeScreen s_welcome;
static WifiStatusScreen s_wifi;
static ChoiceScreen s_choice;
static FacingHelpScreen s_facingHelp;
static FacingScreen s_facing;
static QRScreen s_qr;
static DoneScreen s_done;

Screen* setupScreenFor(ScreenId id) {
  switch (id) {
    case ScreenId::Done: return &s_done;
    case ScreenId::Welcome: return &s_welcome;
    case ScreenId::WifiStatus: return &s_wifi;
    case ScreenId::Choice: return &s_choice;
    case ScreenId::FacingHelp: return &s_facingHelp;
    case ScreenId::Facing: return &s_facing;
    case ScreenId::QR: return &s_qr;
    default: return nullptr;
  }
}

// =====================================================================================
// FLOW
// =====================================================================================
namespace Flow {
enum class Step : uint8_t { None, Location, Facing, GroundVis, GroundStyle, Theme, Finish };
enum class Loc : uint8_t { Idle, Busy, Waiting };

static Step s_step = Step::None;
static Loc s_loc = Loc::Idle;
static uint32_t s_locJob = 0;
static bool s_facingFromSettings = false;
static Net::State s_lastNet = Net::State::Portal;
static uint32_t s_homeVer = 0, s_lastReverseTry = 0;

bool inWizard() { return s_step != Step::None; }
bool themeStep() { return s_step == Step::Theme; }

static void showLocMissing();
static void locEnter();

static void showLocConfirm() {
  s_loc = Loc::Idle;
  String name = g_set.homeName[0] ? String(g_set.homeName)
                                   : String(g_set.homeLat, 4) + ", " + String(g_set.homeLon, 4);
  s_choice.set("Your location", name, {"Yes, that's right", "Change it"}, 0, [](int i) {
    if (i == 0) next();
    else showLocMissing();
  });
  UI::go(ScreenId::Choice);
}

static void showLocMissing() {
  s_loc = Loc::Waiting;
  String desc = Net::online() ? "On your phone, open " + Net::ip() + " to set it" : "Set it on the settings page";
  s_choice.set("Set your location", desc, {"Show QR code", "Use approximate", "Skip for now"}, 0, [](int i) {
    if (i == 0) {
      s_qr.title_ = "Settings page";
      s_qr.url = webUrl();
      s_qr.line1 = Net::ip();
      s_qr.line2 = "flightradar.local";
      s_qr.timeout = false;
      s_qr.onPress_ = [] { showLocMissing(); };
      UI::go(ScreenId::QR);
    } else if (i == 1) {
      g_set.pendMode = PEND_IP;
      locEnter();
    } else {
      next();
    }
  });
  UI::go(ScreenId::Choice);
}

static void startJob(Worker::Job job, const String& title, const String& desc, const char* q = "",
                     float lat = 0, float lon = 0) {
  s_loc = Loc::Busy;
  s_choice.busy(title, desc);
  UI::go(ScreenId::Choice);
  if (Worker::start(job, q, lat, lon)) s_locJob = Worker::jobId();
  else s_locJob = 0;  // worker busy: retried from loop()
}

static void locEnter() {
  if (g_set.pendMode == PEND_SEARCH && g_set.pendQuery[0])
    startJob(Worker::Job::Search, "Finding", String("\"") + g_set.pendQuery + "\"", g_set.pendQuery);
  else if (g_set.pendMode == PEND_IP)
    startJob(Worker::Job::IpLocate, "Finding your area", "Using your internet connection");
  else if (g_set.hasHome && !g_set.homeName[0])
    startJob(Worker::Job::Reverse, "Looking up", String(g_set.homeLat, 4) + ", " + String(g_set.homeLon, 4),
             "", g_set.homeLat, g_set.homeLon);
  else if (g_set.hasHome)
    showLocConfirm();
  else
    showLocMissing();
}

static void locJobDone() {
  Worker::Job job = Worker::job();
  if (Worker::status() == Worker::Status::Error) {
    bool search = job == Worker::Job::Search;
    String desc = String(Worker::error()) + (search ? String(" for \"") + g_set.pendQuery + "\"" : "");
    uint8_t retryMode = g_set.pendMode;  // keep the address so "Try again" can reuse it
    s_loc = Loc::Waiting;
    s_choice.set("Couldn't find it", desc, {"Try again", "Use approximate", "Set on web page", "Skip for now"}, 0,
                 [retryMode](int i) {
                   if (i == 0) { g_set.pendMode = retryMode; locEnter(); }
                   else if (i == 1) { g_set.pendMode = PEND_IP; locEnter(); }
                   else if (i == 2) { g_set.pendMode = PEND_NONE; showLocMissing(); }
                   else next();
                 });
    UI::go(ScreenId::Choice);
    return;
  }
  if (job == Worker::Job::Reverse) {
    const Worker::Place& p = Worker::place(0);
    Settings::setHome(g_set.homeLat, g_set.homeLon, p.name);
    s_homeVer = Settings::homeVersion();
    showLocConfirm();
    return;
  }
  if (job == Worker::Job::IpLocate) {
    s_loc = Loc::Waiting;
    s_choice.set("Approximate", String(Worker::place(0).name) + " (can be miles off)",
                 {"Use this", "Set exact on web"}, 0, [](int i) {
                   if (i == 0) {
                     const Worker::Place& p = Worker::place(0);
                     Settings::setHome(p.lat, p.lon, p.name);
                     s_homeVer = Settings::homeVersion();
                     next();
                   } else {
                     g_set.pendMode = PEND_NONE;
                     showLocMissing();
                   }
                 });
    UI::go(ScreenId::Choice);
    return;
  }
  // search results
  std::vector<String> opts;
  for (int i = 0; i < Worker::count(); i++) opts.push_back(Worker::place(i).name);
  opts.push_back("None of these");
  s_loc = Loc::Waiting;
  s_choice.set("Which one?", "", opts, 0, [](int i) {
    if (i < Worker::count()) {
      const Worker::Place& p = Worker::place(i);
      Settings::setHome(p.lat, p.lon, p.name);
      s_homeVer = Settings::homeVersion();
      next();
    } else {
      g_set.pendMode = PEND_NONE;
      showLocMissing();
    }
  });
  UI::go(ScreenId::Choice);
}

static void showFinish() {
  s_done.onPress_ = [] {
    g_set.setupDone = true;
    Settings::saveNow();
    s_step = Step::None;
    UI::go(ScreenId::Radar);
  };
  UI::go(ScreenId::Done);
}

void next() {
  switch (s_step) {
    case Step::Location:
      s_step = Step::Facing;
      s_facingFromSettings = false;
      s_choice.set("Facing direction", "Turn the map to match the way you face it?",
                   {"North up (skip)", "Yes, set it now"}, 0, [](int i) {
                     if (i == 1) {
                       UI::go(ScreenId::FacingHelp);
                     } else {
                       g_set.facing = 0;
                       Settings::touch();
                       next();
                     }
                   });
      UI::go(ScreenId::Choice);
      break;
    case Step::Facing:
      s_step = Step::GroundVis;
      s_choice.set("On the ground", "Show planes that are taxiing or parked?",
                   {"Always", "Never", "Auto (zoomed in)", "Alternate (fade)"}, g_set.groundVis, [](int i) {
                     g_set.groundVis = i;
                     Settings::touch();
                     next();
                   });
      UI::go(ScreenId::Choice);
      break;
    case Step::GroundVis:
      s_step = Step::GroundStyle;
      s_choice.set("Ground style", "How should they look?", {"Faded", "Outline only", "Small dot"},
                   g_set.groundStyle, [](int i) {
                     g_set.groundStyle = i;
                     Settings::touch();
                     next();
                   });
      UI::go(ScreenId::Choice);
      break;
    case Step::GroundStyle:
      s_step = Step::Theme;
      UI::go(ScreenId::Themes);
      break;
    case Step::Theme:
      s_step = Step::Finish;
      showFinish();
      break;
    default:
      s_step = Step::None;
      UI::go(ScreenId::Radar);
      break;
  }
}

static void startWizard() {
  Serial.println("[flow] setup wizard");
  s_step = Step::Location;
  locEnter();
}

void runFacing(bool fromSettings) {
  s_facingFromSettings = fromSettings;
  UI::go(ScreenId::FacingHelp);
}

void facingDone() {
  if (s_step == Step::Facing) { next(); return; }
  UI::go(s_facingFromSettings ? ScreenId::Settings : ScreenId::Radar);
}

void showWebAddress() {
  if (!Net::online()) {
    UI::toast("Not connected to Wi-Fi");
    return;
  }
  s_qr.title_ = "Settings page";
  s_qr.url = webUrl();
  s_qr.line1 = Net::ip();
  s_qr.line2 = "flightradar.local";
  s_qr.timeout = true;
  s_qr.onPress_ = [] { UI::go(ScreenId::Settings); };
  UI::go(ScreenId::QR);
}

void confirm(const char* t, const char* text, const char* okLabel, std::function<void()> fn) {
  s_choice.set(t, text, {"Cancel", okLabel}, 0, [fn](int i) {
    if (i == 1) fn();
    else UI::go(ScreenId::Settings);
  }, true);
  UI::go(ScreenId::Choice);
}

void begin() {
  s_homeVer = Settings::homeVersion();
  s_lastNet = Net::state();
  if (!Settings::hasWifi()) UI::go(ScreenId::Welcome);
  else if (!g_set.setupDone) UI::go(ScreenId::WifiStatus);
  else UI::go(ScreenId::Radar);
}

static void applyHome() {
  float lat = g_set.hasHome ? g_set.homeLat : SIM_HOME_LAT;
  float lon = g_set.hasHome ? g_set.homeLon : SIM_HOME_LON;
  AircraftStore::setHome(lat, lon);
#if SIM_ENABLED
  Sim::setHome(lat, lon);
#endif
  Feed::homeChanged();
}

void loop(uint32_t now) {
  static bool first = true;
  if (first) { first = false; applyHome(); }

  // ---- Wi-Fi state changes drive the screens
  Net::State st = Net::state();
  ScreenId cur = UI::current();
  if (Web::setupSubmitted() && cur != ScreenId::WifiStatus) UI::go(ScreenId::WifiStatus);
  if (st != s_lastNet) {
    if (st == Net::State::Connected) {
      if (cur == ScreenId::Welcome || cur == ScreenId::WifiStatus) {
        if (!g_set.setupDone && !inWizard()) startWizard();
        else UI::go(ScreenId::Radar);
      }
    } else if (st == Net::State::Failed) {
      UI::go(ScreenId::WifiStatus);
    } else if (st == Net::State::Lost && g_set.setupDone && !inWizard()) {
      UI::go(ScreenId::WifiStatus);
    }
    s_lastNet = st;
  }

  // ---- home location changed (web page or wizard)
  if (Settings::homeVersion() != s_homeVer) {
    s_homeVer = Settings::homeVersion();
    applyHome();
    if (s_step == Step::Location && s_loc == Loc::Waiting &&
        (cur == ScreenId::Choice || cur == ScreenId::QR))
      locEnter();
  }

  // ---- wizard: location lookups
  if (s_step == Step::Location && s_loc == Loc::Busy) {
    if (!s_locJob) {
      if (Worker::status() != Worker::Status::Busy) locEnter();  // retry start
    } else if (Worker::jobId() == s_locJob && Worker::status() != Worker::Status::Busy) {
      s_locJob = 0;
      locJobDone();
    }
  }

  // ---- fill in a missing place name in the background (e.g. coordinates typed on the web page)
  if (!inWizard() && g_set.hasHome && !g_set.homeName[0] && Net::online() &&
      Worker::status() != Worker::Status::Busy && now - s_lastReverseTry > 60000) {
    s_lastReverseTry = now;
    static uint32_t job = 0;
    if (Worker::start(Worker::Job::Reverse, "", g_set.homeLat, g_set.homeLon)) job = Worker::jobId();
    (void)job;
  }
  if (!inWizard() && g_set.hasHome && !g_set.homeName[0] && Worker::job() == Worker::Job::Reverse &&
      Worker::status() == Worker::Status::Done &&
      fabsf(Worker::place(0).lat - g_set.homeLat) < 1e-4f && fabsf(Worker::place(0).lon - g_set.homeLon) < 1e-4f) {
    Settings::setHome(g_set.homeLat, g_set.homeLon, Worker::place(0).name);
    s_homeVer = Settings::homeVersion();
  }
}
}  // namespace Flow
