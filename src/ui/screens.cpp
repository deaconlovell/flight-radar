// All on-device screens: Radar, Menu, Themes and the list-style screens.
#include <functional>
#include <vector>
#include "ui.h"
#include "gfx_util.h"
#include "theme.h"
#include "map/mapdata.h"
#include "sys/sun.h"
#include "radar_view.h"
#include "settings/settings.h"
#include "input/encoder.h"
#include "model/aircraft.h"
#include "sys/sysinfo.h"
#include "flow.h"
#include "net/net.h"
#include "net/feed.h"

Screen* setupScreenFor(ScreenId id);     // screens_setup.cpp
Screen* aircraftScreenFor(ScreenId id);  // screens_aircraft.cpp

static constexpr int CX = SCREEN_CX, CY = SCREEN_CY;

static void backToMenu();  // "< Back" from a sub-screen

// =====================================================================================
// RADAR (home)
// =====================================================================================
static const char* LAYER_NAMES[LAYER_COUNT] = {"Radar only", "+ Map outlines", "+ Airports",
                                               "+ Aircraft labels", "+ Trails"};

class RadarScreen : public Screen {
 public:
  void onRotate(int steps) override {
    int ni = constrain((int)g_set.rangeIdx - steps, 0, RANGE_COUNT - 1);
    if (ni == g_set.rangeIdx) return;
    g_set.rangeIdx = ni;
    UI::toast(Units::dist(RadarView::rangeNm()), true);
    Feed::rangeChanged(millis());  // refetch the wider/narrower area once turning stops
  }
  void onPress() override {
    g_set.layer = (g_set.layer + 1) % LAYER_COUNT;
    Settings::touch();
    String msg = LAYER_NAMES[g_set.layer];
    if (g_set.layer == 1 || g_set.layer == 2) msg += " *";  // map data arrives in stage 6
    UI::toast(msg);
  }
  void draw(LGFX_Sprite& fb, uint32_t now) override { RadarView::draw(fb, now, g_set.layer); }
  bool timesOut() const override { return false; }
  bool showsAircraft() const override { return true; }
};

// =====================================================================================
// MENU: carousel of vector icons around the dial, label boxed underneath
// =====================================================================================
class MenuScreen : public Screen {
  static constexpr int N = 6;
  const char* LABELS[N] = {"RADAR", "AIRCRAFT", "FILTERS", "THEMES", "SETTINGS", "INFO"};
  const ScreenId IDS[N] = {ScreenId::Radar, ScreenId::Aircraft, ScreenId::Filters,
                           ScreenId::Themes, ScreenId::Settings, ScreenId::Info};
  int _target = 0;
  float _pos = 0;
  uint32_t _last = 0;
  LGFX_Sprite _snap;       // dimmed radar captured when the menu opens
  bool _snapValid = false;

  int index() const { return ((_target % N) + N) % N; }

 public:
  void enter() override {
    _pos = _target;
    _last = millis();
    _snapValid = false;
    if (!_snap.getBuffer()) {
      _snap.setPsram(true);
      _snap.setColorDepth(16);
      _snap.createSprite(SCREEN_W, SCREEN_H);
    }
  }
  void leave() override { _snapValid = false; }
  void onRotate(int steps) override { _target += steps; }
  void onPress() override { UI::go(IDS[index()]); }

  void draw(LGFX_Sprite& fb, uint32_t now) override {
    float dt = (now - _last) / 1000.0f;
    _last = now;
    _pos += (_target - _pos) * min(1.0f, dt * 12);
    const Theme& t = Themes::cur();

    // Background: the radar frozen at the moment the menu opened (cheap to redraw)
    if (_snapValid) {
      memcpy(fb.getBuffer(), _snap.getBuffer(), SCREEN_W * SCREEN_H * 2);
    } else {
      RadarView::draw(fb, now, g_set.layer);
      G::dim(fb);
      if (t.bg > 0x808080) G::dim(fb);  // light themes need more dimming for contrast
      if (_snap.getBuffer()) {
        memcpy(_snap.getBuffer(), fb.getBuffer(), SCREEN_W * SCREEN_H * 2);
        _snapValid = true;
      }
    }

    // 3D carousel: icons on a ring seen from slightly above; selected one front and centre
    const float rx = 70, lift = 22;  // ring half-width, how far back items rise
    const int frontY = CY - 12;
    fb.drawEllipse(CX, frontY - lift, rx, lift, G::cm(t.panel, t.ring, 0.6f));

    struct Item { int i; float z, x, y, r; };
    Item it[N];
    for (int i = 0; i < N; i++) {
      float rel = i - _pos;
      rel -= N * floorf((rel + N / 2.0f) / N);
      float a = rel * (360.0f / N) * DEG_TO_RAD;
      float z = cosf(a);                   // 1 = front, -1 = back
      float depth = (z + 1) * 0.5f;
      it[i] = {i, z, CX + rx * sinf(a), frontY - lift * (1 - z), 8 + 20 * depth * depth};
    }
    // paint back to front
    for (int a = 1; a < N; a++)
      for (int b = a; b > 0 && it[b].z < it[b - 1].z; b--) std::swap(it[b], it[b - 1]);

    uint16_t panel = G::c(t.panel);
    for (int k = 0; k < N; k++) {
      const Item& m = it[k];
      float depth = (m.z + 1) * 0.5f;
      int x = lroundf(m.x), y = lroundf(m.y), r = lroundf(m.r);
      bool sel = k == N - 1 && m.z > 0.85f;
      if (sel) {
        int h = r + 9;
        fb.fillRoundRect(x - h, y - h, 2 * h, 2 * h, 10, panel);
        fb.drawRoundRect(x - h, y - h, 2 * h, 2 * h, 10, G::c(t.highlight));
        fb.drawRoundRect(x - h + 1, y - h + 1, 2 * h - 2, 2 * h - 2, 9, G::c(t.highlight));
        G::icon(fb, m.i, x, y, r, G::c(t.highlight), panel);
      } else {
        uint16_t disc = G::cm(t.bg, t.panel, 0.4f + 0.6f * depth);
        fb.fillCircle(x, y, r + 5, disc);
        G::icon(fb, m.i, x, y, r, G::cm(t.panel, t.text, 0.25f + 0.6f * depth), disc);
      }
    }

    G::textBox(fb, LABELS[index()], CX, CY + 42, &fonts::FreeSansBold9pt7b, G::c(t.text),
               G::c(t.panel), G::c(t.highlight), 14, 5);
    // position dots
    for (int i = 0; i < N; i++) {
      int x = CX - (N - 1) * 6 + i * 12;
      if (i == index()) fb.fillCircle(x, CY + 68, 3, G::c(t.highlight));
      else fb.fillCircle(x, CY + 68, 2, G::cm(t.panel, t.dim, 0.7f));
    }
  }
};

// =====================================================================================
// THEMES: rotate to preview live, press to apply
// =====================================================================================
class ThemesScreen : public Screen {
  int _sel = 0;  // 0 = Back, 1.. = themes (no Back during the setup wizard)
  void preview() { Themes::setPreview(_sel ? _sel - 1 : -1); }

 public:
  void enter() override { _sel = g_set.theme % Themes::count() + 1; preview(); }
  void leave() override { Themes::setPreview(-1); }
  bool timesOut() const override { return !Flow::themeStep(); }
  void onRotate(int steps) override {
    _sel = constrain(_sel + steps, Flow::themeStep() ? 1 : 0, (int)Themes::count());
    preview();
  }
  void onPress() override {
    if (_sel == 0) { backToMenu(); return; }
    g_set.theme = _sel - 1;
    Settings::touch();
    Themes::setPreview(-1);
    if (Flow::themeStep()) { Flow::next(); return; }
    UI::go(ScreenId::Radar);
    UI::toast(String(Themes::cur().name));
  }
  void draw(LGFX_Sprite& fb, uint32_t now) override {
    RadarView::draw(fb, now, g_set.layer);
    const Theme& t = Themes::cur();
    G::textBox(fb, Flow::themeStep() ? "PICK A THEME" : "THEMES", CX, CY - 56, &fonts::Font2, G::c(t.dim), G::c(t.panel), G::c(t.ring), 8, 1);
    if (_sel == 0) {
      G::textBox(fb, "  Back", CX, CY + 40, &fonts::FreeSansBold9pt7b, G::c(t.text), G::c(t.panel),
                 G::c(t.highlight), 14, 5);
      fb.setFont(&fonts::FreeSansBold9pt7b);
      G::chevronLeft(fb, CX - fb.textWidth("  Back") / 2 - 6, CY + 40, 10, G::c(t.text));
      return;
    }
    G::textBox(fb, t.name, CX, CY + 40, &fonts::FreeSansBold9pt7b, G::c(t.text), G::c(t.panel),
               G::c(t.highlight), 12, 5);
    // swatches: altitude bands + highlight + emergency
    uint32_t sw[7] = {t.alt[0], t.alt[1], t.alt[2], t.alt[3], t.alt[4], t.highlight, t.emergency};
    const int w = 12, gap = 3, x0 = CX - (7 * w + 6 * gap) / 2, y0 = CY + 58;
    for (int i = 0; i < 7; i++) {
      fb.fillRect(x0 + i * (w + gap), y0, w, 10, G::c(sw[i]));
      fb.drawRect(x0 + i * (w + gap), y0, w, 10, G::c(t.ring));
    }
    char idx[12];
    snprintf(idx, sizeof idx, "%d / %d", _sel, Themes::count());
    fb.setFont(&fonts::Font0);
    fb.setTextDatum(middle_center);
    fb.setTextColor(G::c(t.dim));
    fb.drawString(idx, CX, CY + 76);
  }
  bool showsAircraft() const override { return true; }
};

// =====================================================================================
// Generic list screen (Settings, Filters, Info, placeholders)
// =====================================================================================
struct ListItem {
  enum Kind : uint8_t { BACK, ACTION, CYCLE, ADJUST, INFO } kind;
  const char* label;
  std::function<String()> value;
  std::function<void(int)> change;  // CYCLE: called with +1 on press; ADJUST: steps while editing
  std::function<void()> action;
};

class ListScreen : public Screen {
  const char* _title;
  std::vector<ListItem> _items;
  int _sel = 0;
  float _pos = 0;
  bool _editing = false;
  uint32_t _last = 0;

 public:
  ListScreen(const char* title, std::vector<ListItem> items) : _title(title), _items(std::move(items)) {}

  void enter() override { _sel = 0; _pos = 0; _editing = false; _last = millis(); }
  void onRotate(int steps) override {
    ListItem& it = _items[_sel];
    if (_editing && it.change) { it.change(steps); Settings::touch(); return; }
    _sel = constrain(_sel + steps, 0, (int)_items.size() - 1);
  }
  void onPress() override {
    ListItem& it = _items[_sel];
    switch (it.kind) {
      case ListItem::BACK: backToMenu(); break;
      case ListItem::ACTION: if (it.action) it.action(); break;
      case ListItem::CYCLE: if (it.change) { it.change(1); Settings::touch(); } break;
      case ListItem::ADJUST: _editing = !_editing; break;
      default: break;
    }
  }

  void draw(LGFX_Sprite& fb, uint32_t now) override {
    float dt = (now - _last) / 1000.0f;
    _last = now;
    _pos += (_sel - _pos) * min(1.0f, dt * 14);

    const Theme& t = Themes::cur();
    fb.fillScreen(G::c(t.bg));
    fb.drawCircle(CX, CY, 117, G::cm(t.bg, t.ring, 0.6f));

    // title sits well inside the clear part of the dome
    fb.setFont(&fonts::FreeSansBold9pt7b);
    fb.setTextDatum(middle_center);
    fb.setTextColor(G::c(t.highlight));
    G::marquee(fb, _title, CX - G::halfChord(70) + 12, CY - 62, 2 * G::halfChord(70) - 24);
    fb.drawFastHLine(CX - 40, CY - 50, 80, G::cm(t.bg, t.ring, 0.8f));

    const int rowH = 30, baseY = CY + 10;
    for (int i = 0; i < (int)_items.size(); i++) {
      float rel = i - _pos;
      int y = baseY + lroundf(rel * rowH);
      if (y < CY - 38 || y > CY + 80) continue;
      const ListItem& it = _items[i];
      bool sel = i == _sel;
      int half = G::halfChord(abs(y - CY) + 12) - 4;
      if (half < 30) continue;
      float fade = 1.0f - min(0.65f, fabsf(rel) * 0.3f);

      if (sel) {
        fb.fillRoundRect(CX - half, y - 13, half * 2, 26, 8, G::c(t.panel));
        fb.drawRoundRect(CX - half, y - 13, half * 2, 26, 8, G::c(_editing ? t.highlight : t.ring));
      }
      uint16_t fg = sel ? G::c(t.text) : G::cm(t.bg, t.text, 0.7f * fade);
      uint16_t vc = sel ? G::c(_editing ? t.highlight : t.highlight) : G::cm(t.bg, t.dim, fade);
      fb.setFont(&fonts::FreeSans9pt7b);
      fb.setTextColor(fg);

      if (it.kind == ListItem::BACK) {
        G::chevronLeft(fb, CX - 30, y, 10, fg);
        fb.setTextDatum(middle_left);
        fb.drawString("Back", CX - 14, y);
        continue;
      }
      String val = it.value ? it.value() : String();
      if (!val.length()) {  // label only, centred
        if (it.kind == ListItem::INFO) fb.setFont(&fonts::Font2);
        G::marquee(fb, it.label, CX - half + 8, y, half * 2 - 16);
        continue;
      }
      if (sel && _editing) val = "< " + val + " >";
      // label left, value right; when both don't fit, each gets a share and scrolls within it
      int avail = half * 2 - 16, gap = 8;
      int lw = fb.textWidth(it.label), vw = fb.textWidth(val);
      if (lw + vw + gap > avail) {
        lw = min(lw, max(avail - vw - gap, avail * 45 / 100));
        vw = avail - lw - gap;
      }
      G::marquee(fb, it.label, CX - half + 8, y, lw, 0);
      fb.setTextColor(vc);
      G::marquee(fb, val, CX + half - 8 - vw, y, vw, 2);
    }
  }
};

// =====================================================================================
// Screen instances
// =====================================================================================
static String compass(int deg) {
  static const char* P[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return String(P[((deg + 22) % 360) / 45]) + "  " + String(deg);  // fonts are ASCII-only
}
static String onOff3(uint8_t v) { static const char* n[] = {"Theme", "On", "Off"}; return n[v % 3]; }
static String catOn(uint8_t group) { return (g_set.catMask & (1 << group)) ? "Show" : "Hide"; }

static RadarScreen s_radar;
static MenuScreen s_menu;
static ThemesScreen s_themes;

static ListScreen s_settings("SETTINGS", {
    {ListItem::BACK, "Back"},
    {ListItem::ACTION, "Facing", [] { return compass(g_set.facing); }, nullptr,
     [] { Flow::runFacing(true); }},
    {ListItem::CYCLE, "Distance", [] { return String(Units::distName(g_set.distUnit)); },
     [](int) { g_set.distUnit = (g_set.distUnit + 1) % 3; }},
    {ListItem::CYCLE, "Altitude", [] { return String(Units::altName(g_set.altUnit)); },
     [](int) { g_set.altUnit = (g_set.altUnit + 1) % 2; }},
    {ListItem::CYCLE, "Speed", [] { return String(Units::spdName(g_set.spdUnit)); },
     [](int) { g_set.spdUnit = (g_set.spdUnit + 1) % 3; }},
    {ListItem::CYCLE, "Start range", [] { return Units::dist(RANGES_NM[g_set.defaultRange]); },
     [](int) { g_set.defaultRange = (g_set.defaultRange + 1) % RANGE_COUNT; g_set.rangeIdx = g_set.defaultRange; }},
    {ListItem::CYCLE, "Knob", [] { return String(g_set.encReversed ? "Reversed" : "Normal"); },
     [](int) { g_set.encReversed = !g_set.encReversed; Encoder::setReversed(g_set.encReversed); }},
    {ListItem::CYCLE, "Auto night", [] { return String(g_set.autoNight ? "On" : "Off"); },
     [](int) { g_set.autoNight = !g_set.autoNight; }},
    {ListItem::CYCLE, "Night theme", [] { return String(Themes::get(g_set.nightTheme).name); },
     [](int) { g_set.nightTheme = (g_set.nightTheme + 1) % Themes::count(); }},
    {ListItem::CYCLE, "Sweep", [] { return onOff3(g_set.sweep); },
     [](int) { g_set.sweep = (g_set.sweep + 1) % 3; }},
    {ListItem::CYCLE, "Refresh", [] { return String(g_set.refreshSec) + " s"; },
     [](int) {
       static const uint8_t opts[] = {8, 10, 15, 20, 30};
       int k = 0;
       while (k < 5 && opts[k] <= g_set.refreshSec) k++;
       g_set.refreshSec = opts[k % 5];
     }},
    {ListItem::ACTION, "Web settings", [] { return String("QR"); }, nullptr, [] { Flow::showWebAddress(); }},
    {ListItem::ACTION, "Forget Wi-Fi", nullptr, nullptr, [] {
       Flow::confirm("Forget Wi-Fi?", "Restarts in setup mode. Your other settings stay.", "Forget",
                     [] { Net::resetWifi(); });
     }},
    {ListItem::ACTION, "Factory reset", nullptr, nullptr, [] {
       Flow::confirm("Factory reset?", "Erases everything and starts setup again.", "Erase all",
                     [] { Settings::factoryReset(); });
     }},
});

static ListScreen s_filters("FILTERS", {
    {ListItem::BACK, "Back"},
    {ListItem::CYCLE, "Ground",
     [] { static const char* n[] = {"Always", "Never", "Auto", "Alternate"}; return String(n[g_set.groundVis % 4]); },
     [](int) { g_set.groundVis = (g_set.groundVis + 1) % 4; }},
    {ListItem::CYCLE, "Style",
     [] { static const char* n[] = {"Faded", "Outline", "Dot"}; return String(n[g_set.groundStyle % 3]); },
     [](int) { g_set.groundStyle = (g_set.groundStyle + 1) % 3; }},
    {ListItem::ADJUST, "Lowest",
     [] { return g_set.altMin ? Units::alt(ALT_MIN_FT[g_set.altMin]) : String("Any"); },
     [](int s) {
       g_set.altMin = constrain((int)g_set.altMin + s, 0, ALT_MIN_COUNT - 1);
       // keep min below max
       while (ALT_MAX_FT[g_set.altMax] && ALT_MAX_FT[g_set.altMax] <= ALT_MIN_FT[g_set.altMin]) g_set.altMax++;
     }},
    {ListItem::ADJUST, "Highest",
     [] { int32_t f = ALT_MAX_FT[g_set.altMax]; return f ? Units::alt(f) : String("Any"); },
     [](int s) {
       int v = constrain((int)g_set.altMax + s, 0, ALT_MAX_COUNT - 1);
       if (ALT_MAX_FT[v] && ALT_MAX_FT[v] <= ALT_MIN_FT[g_set.altMin]) return;
       g_set.altMax = v;
     }},
    {ListItem::CYCLE, "Airliners", [] { return catOn(CAT_LARGE); }, [](int) { g_set.catMask ^= 1 << CAT_LARGE; }},
    {ListItem::CYCLE, "Light planes", [] { return catOn(CAT_LIGHT); }, [](int) { g_set.catMask ^= 1 << CAT_LIGHT; }},
    {ListItem::CYCLE, "Helicopters", [] { return catOn(CAT_HELI); }, [](int) { g_set.catMask ^= 1 << CAT_HELI; }},
    {ListItem::CYCLE, "Other", [] { return catOn(CAT_OTHER); }, [](int) { g_set.catMask ^= 1 << CAT_OTHER; }},
    {ListItem::CYCLE, "Emergencies", [] { return String(g_set.emergOnly ? "Only" : "Always"); },
     [](int) { g_set.emergOnly = !g_set.emergOnly; }},
    {ListItem::ACTION, "Show everything", nullptr, nullptr, [] {
       g_set.altMin = 0;
       g_set.altMax = ALT_MAX_COUNT - 1;
       g_set.catMask = 0x0F;
       g_set.emergOnly = false;
       Settings::touch();
       UI::toast("Filters cleared");
     }},
});

static ListScreen s_info("INFO", {
    {ListItem::BACK, "Back"},
    {ListItem::INFO, "Data", [] {
       if (SIM_ENABLED) return String("Simulated");
       if (!Feed::everOk()) return String(Feed::lastFailed() ? "Error" : "Waiting");
       return String(Feed::sourceName());
     }},
    {ListItem::INFO, "Updated", [] {
       if (!Feed::everOk()) return String("never");
       uint32_t s = (millis() - Feed::lastOkMs()) / 1000;
       return String(s < 120 ? String(s) + " s ago" : String(s / 60) + " min ago");
     }},
    {ListItem::INFO, "Aircraft", [] {
       int vis = 0;
       uint32_t now = millis();
       for (int i = 0; i < AircraftStore::capacity(); i++) {
         Aircraft* a = AircraftStore::slot(i);
         if (a && RadarView::isVisible(*a, now) && a->distNm <= RadarView::rangeNm()) vis++;
       }
       return String(vis) + " of " + String(AircraftStore::count());
     }},
    {ListItem::INFO, "Problem", [] {
       const char* e = Feed::lastError();
       return e[0] ? String(e) : String("none");
     }},
    {ListItem::INFO, "Wi-Fi", [] { return Net::online() ? Net::ssid() : String("offline"); }},
    {ListItem::INFO, "Signal", [] { return Net::online() ? String(Net::rssi()) + " dBm" : String("-"); }},
    {ListItem::INFO, "Address", [] { return Net::online() ? Net::ip() : String("-"); }},
    {ListItem::INFO, "flightradar.local"},
    {ListItem::INFO, "Location", [] { return g_set.hasHome ? String(g_set.homeName) : String("not set"); }},
    {ListItem::INFO, "Uptime", [] { return SysInfo::uptime(); }},
    {ListItem::INFO, "Heap", [] { return String(ESP.getFreeHeap() / 1024) + " KB"; }},
    {ListItem::INFO, "PSRAM", [] { return String(ESP.getFreePsram() / 1024) + " KB"; }},
    {ListItem::INFO, "Frame rate", [] { return String(Display::fps(), 0) + " fps"; }},
    {ListItem::INFO, "Map", [] { return MapData::status(); }},
    {ListItem::INFO, "Sun", [] {
       if (!g_set.hasHome || !Sun::timeValid()) return String("waiting for clock");
       return String(String(Sun::isNight() ? "night" : "day") + (g_set.autoNight ? " (auto)" : ""));
     }},
    {ListItem::INFO, "Firmware", [] { return String(FW_VERSION); }},
    {ListItem::INFO, "Aircraft data:"},
    {ListItem::INFO, "adsb.fi / adsb.lol /"},
    {ListItem::INFO, "airplanes.live"},
    {ListItem::INFO, "Photos: planespotters.net"},
    {ListItem::INFO, "Map: Natural Earth,"},
    {ListItem::INFO, "OurAirports"},
});

Screen* screenFor(ScreenId id) {
  if (Screen* s = setupScreenFor(id)) return s;
  if (Screen* s = aircraftScreenFor(id)) return s;
  switch (id) {
    case ScreenId::Menu: return &s_menu;
    case ScreenId::Filters: return &s_filters;
    case ScreenId::Themes: return &s_themes;
    case ScreenId::Settings: return &s_settings;
    case ScreenId::Info: return &s_info;
    default: return &s_radar;
  }
}

static void backToMenu() {
  UI::go(ScreenId::Radar);  // so a long press in the menu returns to the radar
  UI::openMenu();
}
