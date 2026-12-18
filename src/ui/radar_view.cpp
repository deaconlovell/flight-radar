#include "radar_view.h"
#include "gfx_util.h"
#include "theme.h"
#include "settings/settings.h"
#include "model/aircraft.h"
#include "model/geo.h"
#include "net/net.h"
#include "net/feed.h"

namespace Status {
State get() {
  if (!Net::online()) return NO_WIFI;
  if (SIM_ENABLED) return SIM;
  uint32_t every = max<uint32_t>(g_set.refreshSec, MIN_REFRESH_S) * 1000UL;
  uint32_t age = Feed::everOk() ? millis() - Feed::lastOkMs() : UINT32_MAX;
  if (Feed::lastFailed() && age > 3 * every) return ERROR;  // red: no data for a while
  if (age > every * 5 / 2) return STALE;                     // amber: late, or first poll pending
  return OK;
}
}

namespace RadarView {
static constexpr int CX = SCREEN_CX, CY = SCREEN_CY;
static LGFX_Sprite s_base;  // background + rings + labels, rebuilt only when needed
static bool s_baseOk = false;
static uint32_t s_key = 0xFFFFFFFF;

float rangeNm() { return RANGES_NM[g_set.rangeIdx % RANGE_COUNT]; }
float pxPerNm() { return RANGE_PX / rangeNm(); }

bool project(float distNm, float brgDeg, float& x, float& y) {
  float r = distNm * pxPerNm();
  float a = (brgDeg - g_set.facing) * DEG_TO_RAD;
  x = CX + r * sinf(a);
  y = CY - r * cosf(a);
  return r <= 118;
}

bool projectLatLon(float lat, float lon, float& x, float& y) {
  float d, b;
  Geo::distBrg(AircraftStore::homeLat(), AircraftStore::homeLon(), lat, lon, d, b);
  return project(d, b, x, y);
}

bool isVisible(const Aircraft& a, uint32_t now) {
  if (a.isEmergency()) return true;  // emergencies always show, whatever the filters
  if (g_set.emergOnly) return false;
  if (!(g_set.catMask & (1 << a.catGroup()))) return false;
  if (!a.d.ground) {
    if (!a.d.hasAlt) return true;  // unknown altitude: don't hide it
    if (a.d.alt < ALT_MIN_FT[g_set.altMin % ALT_MIN_COUNT]) return false;
    int32_t mx = ALT_MAX_FT[g_set.altMax % ALT_MAX_COUNT];
    return !mx || a.d.alt <= mx;
  }
  switch (g_set.groundVis) {
    case GROUND_NEVER: return false;
    case GROUND_AUTO: return rangeNm() <= GROUND_AUTO_MAX_NM;
    default: return true;  // ALWAYS, ALTERNATE (fades in draw)
  }
}

void begin() {
  s_base.setPsram(true);
  s_base.setColorDepth(16);
  s_baseOk = s_base.createSprite(SCREEN_W, SCREEN_H) != nullptr;
  if (!s_baseOk) Serial.println("!! radar base layer allocation failed");
}

static void rings(LGFX_Sprite& s, const Theme& t) {
  uint16_t rc = G::c(t.ring);
  for (int k = 1; k <= 3; k++) s.drawCircle(CX, CY, RANGE_PX * k / 3, rc);
  s.drawCircle(CX, CY, RANGE_PX - 1, rc);
}

static void buildBase(const Theme& t) {
  LGFX_Sprite& s = s_base;
  s.fillScreen(G::c(t.bg));
  // faint cross-hair
  uint16_t cross = G::cm(t.bg, t.ring, 0.45f);
  s.drawFastHLine(CX - RANGE_PX, CY, RANGE_PX * 2, cross);
  s.drawFastVLine(CX, CY - RANGE_PX, RANGE_PX * 2, cross);
  rings(s, t);
  // home marker
  s.fillCircle(CX, CY, 2, G::c(t.text));

  // range label inside the outer ring, bottom
  s.setFont(&fonts::Font2);
  s.setTextDatum(middle_center);
  s.setTextColor(G::c(t.ringText));
  s.drawString(Units::dist(rangeNm()), CX, CY + RANGE_PX - 11);

  // true-north marker: triangle on the rim, "N" just inside the ring
  float a = -(float)g_set.facing * DEG_TO_RAD;
  float sa = sinf(a), ca = cosf(a);
  auto P = [&](float r, float off, int32_t& x, int32_t& y) {
    x = lroundf(CX + r * sa + off * ca);
    y = lroundf(CY - r * ca + off * sa);
  };
  int32_t x0, y0, x1, y1, x2, y2, nx, ny;
  P(RANGE_PX + 2, 0, x0, y0);
  P(RANGE_PX + 11, -5, x1, y1);
  P(RANGE_PX + 11, 5, x2, y2);
  s.fillTriangle(x0, y0, x1, y1, x2, y2, G::c(t.ringText));
  P(RANGE_PX - 12, 0, nx, ny);
  s.setTextColor(G::c(t.ringText));
  s.drawString("N", nx, ny);
}

static void ensureBase() {
  uint32_t key = (Themes::curIndex() << 24) ^ (g_set.rangeIdx << 20) ^ (g_set.distUnit << 18) ^
                 g_set.facing;
  if (key == s_key) return;
  s_key = key;
  buildBase(Themes::cur());
}

static float sweepAngle(uint32_t now) {  // screen angle, 0 = up, clockwise
  return (now % SWEEP_PERIOD_MS) * 360.0f / SWEEP_PERIOD_MS;
}

static void drawSweep(LGFX_Sprite& fb, const Theme& t, uint32_t now) {
  float a = sweepAngle(now);
  const int segs = t.phosphor ? 30 : 18;
  const float segDeg = 3.0f;
  const float strength = t.phosphor ? 0.55f : 0.28f;
  // thin triangles instead of fillArc (much faster; a 3 deg chord is visually identical)
  const float R = RANGE_PX - 2;
  for (int i = segs - 1; i >= 0; i--) {
    float f = 1.0f - (float)i / segs;
    uint16_t col = G::cm(t.bg, t.sweep, strength * f * f);
    float a1 = (a - i * segDeg) * DEG_TO_RAD, a0 = (a - (i + 1) * segDeg - 0.4f) * DEG_TO_RAD;
    fb.fillTriangle(CX, CY, lroundf(CX + R * sinf(a0)), lroundf(CY - R * cosf(a0)),
                    lroundf(CX + R * sinf(a1)), lroundf(CY - R * cosf(a1)), col);
  }
  float r = (a - 0) * DEG_TO_RAD;
  fb.drawLine(CX, CY, CX + (RANGE_PX - 2) * sinf(r), CY - (RANGE_PX - 2) * cosf(r), G::c(t.sweep));
  rings(fb, t);  // keep the rings on top of the wedge
}

struct Rect { int16_t x, y, w, h; };

static void drawTrail(LGFX_Sprite& fb, const Aircraft& a, uint32_t col, uint32_t bg, float alpha) {
  float px = 0, py = 0;
  bool have = false;
  int n = a.trailLen;
  for (int i = 0; i <= n; i++) {
    float lat = i < n ? a.trailAt(i).lat : a.lat;
    float lon = i < n ? a.trailAt(i).lon : a.lon;
    float x, y;
    projectLatLon(lat, lon, x, y);
    if (have) {
      float f = alpha * (0.25f + 0.75f * i / (float)(n ? n : 1));
      fb.drawLine(px, py, x, y, G::cm(bg, col, f));
    }
    px = x; py = y; have = true;
  }
}

void draw(LGFX_Sprite& fb, uint32_t now, uint8_t layer) {
  const Theme& t = Themes::cur();
  if (s_baseOk) {
    ensureBase();
    memcpy(fb.getBuffer(), s_base.getBuffer(), SCREEN_W * SCREEN_H * 2);
  } else {
    fb.fillScreen(G::c(t.bg));
    rings(fb, t);
  }
  bool sweep = Themes::sweepVisible();
  if (sweep) drawSweep(fb, t, now);
  float sw = sweepAngle(now);

  // layer 2/3 (map, airports) render from LittleFS data in stage 6

  bool flashOn = (now / EMERGENCY_FLASH_MS) % 2 == 0;
  float altPhase = 0.5f + 0.5f * sinf(now * (TWO_PI / 6000.0f));  // ground "Alternate" fade

  // trails first so the symbols sit on top
  if (layer >= 4) {
    for (int i = 0; i < AircraftStore::capacity(); i++) {
      Aircraft* a = AircraftStore::slot(i);
      if (a && isVisible(*a, now) && a->distNm * pxPerNm() < 125)
        drawTrail(fb, *a, t.trail, t.bg, 0.8f);
    }
  }

  Rect labels[40];
  int nLabels = 0;
  fb.setFont(&fonts::Font0);
  fb.setTextDatum(middle_left);

  for (int i = 0; i < AircraftStore::capacity(); i++) {
    Aircraft* a = AircraftStore::slot(i);
    if (!a || !isVisible(*a, now)) continue;
    float x, y;
    if (!project(a->distNm, a->brg, x, y)) continue;
    float heading = a->trackDisp - g_set.facing;

    if (a->isEmergency()) {
      uint16_t ec = G::c(t.emergency);
      if (flashOn) {
        G::triangle(fb, x, y, heading, 8, ec);
        fb.drawCircle(x, y, 11, ec);
      } else {
        G::triangle(fb, x, y, heading, 8, ec, true);
      }
      continue;
    }

    uint32_t col = t.alt[a->altBand()];
    float glow = 1.0f;
    if (t.phosphor && sweep) {  // blips brighten as the sweep passes, then fade
      float scr = fmodf(a->brg - g_set.facing + 360, 360);
      float since = fmodf(sw - scr + 360, 360) / 360.0f;
      glow = 1.0f - 0.65f * since;
    }

    if (a->d.ground) {
      float fade = g_set.groundVis == GROUND_ALTERNATE ? altPhase : 1.0f;
      uint32_t gc = G::mix(t.bg, col, 0.9f * fade * glow);
      switch (g_set.groundStyle) {
        case GSTYLE_OUTLINE: G::triangle(fb, x, y, heading, 5, G::c(gc), true); break;
        case GSTYLE_DOT: fb.fillCircle(x, y, 1, G::c(gc)); break;
        default: G::triangle(fb, x, y, heading, 5, G::cm(t.bg, gc, 0.55f)); break;
      }
    } else {
      G::triangle(fb, x, y, heading, 6, G::cm(t.bg, col, glow));
    }

    // labels: callsign, only inside the safe circle, skip if overlapping one already placed
    if (layer >= 3 && nLabels < 40) {
      const char* txt = a->d.flight[0] ? a->d.flight : a->d.type;
      if (!txt[0]) continue;
      int w = fb.textWidth(txt), h = 8;
      int lx = x + 8, ly = y - h / 2;
      if (lx + w > CX + G::halfChord(ly - CY)) lx = x - 8 - w;  // flip left near the edge
      float dx = (lx + w / 2) - CX, dy = (ly + h / 2) - CY;
      if (dx * dx + dy * dy > (SAFE_RADIUS - 6) * (SAFE_RADIUS - 6)) continue;
      bool clash = false;
      for (int k = 0; k < nLabels && !clash; k++) {
        const Rect& r = labels[k];
        clash = lx < r.x + r.w + 2 && lx + w + 2 > r.x && ly < r.y + r.h + 1 && ly + h + 1 > r.y;
      }
      if (clash) continue;
      labels[nLabels++] = {(int16_t)lx, (int16_t)ly, (int16_t)w, (int16_t)h};
      fb.setTextColor(G::cm(t.bg, t.text, a->d.ground ? 0.5f : 0.85f));
      fb.drawString(txt, lx, ly + h / 2);
    }
  }

  // status dot at the bottom inside the safe circle
  uint32_t dc;
  switch (Status::get()) {
    case Status::OK: dc = 0x20C040; break;
    case Status::STALE: dc = 0xE0A000; break;
    case Status::ERROR: dc = 0xD03030; break;
    case Status::SIM: dc = 0x3080FF; break;
    default: dc = 0x707070; break;
  }
  if (Status::get() == Status::NO_WIFI) fb.drawCircle(CX, CY + RANGE_PX + 5, 3, G::c(dc));
  else fb.fillCircle(CX, CY + RANGE_PX + 5, 3, G::cm(t.bg, dc, 0.8f));
}

void drawEmergencyRim(LGFX_Sprite& fb, uint32_t now) {
  if (!AircraftStore::emergencyCount() || (now / EMERGENCY_FLASH_MS) % 2) return;
  uint16_t ec = G::c(Themes::cur().emergency);
  for (int i = 0; i < AircraftStore::capacity(); i++) {
    Aircraft* a = AircraftStore::slot(i);
    if (!a || !a->isEmergency()) continue;
    float ang = (a->brg - g_set.facing) * DEG_TO_RAD;
    fb.fillCircle(CX + 98 * sinf(ang), CY - 98 * cosf(ang), 5, ec);  // just outside the safe circle
  }
}
}  // namespace RadarView
