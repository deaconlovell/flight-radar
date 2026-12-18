#include "feed.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <StreamUtils.h>
#include <LovyanGFX.hpp>
#include "stb_image.h"
#include "config.h"
#include "net.h"
#include "settings/settings.h"
#include "model/aircraft.h"
#include "model/geo.h"
#include "ui/radar_view.h"

namespace Feed {
struct Source {
  const char* name;
  const char* fmt;      // printf: lat, lon, radius
  const char* listKey;  // JSON key of the aircraft array
  uint32_t minGapMs;    // never ask this source more often (daily quotas)
  uint32_t blockedUntil;
  uint32_t lastTryMs;
};
// adsb.fi: open data, ~1 req/s, no daily quota. airplanes.live: now wants a paid plan (403), retried hourly.
// adsb.lol: keyless use is capped at 500 requests/day per IP, so it is a slow last resort.
static constexpr int SRC_COUNT = 3;
static Source s_src[SRC_COUNT] = {
    {"adsb.fi", "https://opendata.adsb.fi/api/v2/lat/%.4f/lon/%.4f/dist/%d", "\"aircraft\"", 0, 0, 0},
    {"airplanes.live", "https://api.airplanes.live/v2/point/%.4f/%.4f/%d", "\"ac\"", 0, 0, 0},
    {"adsb.lol", "https://api.adsb.lol/v2/lat/%.4f/lon/%.4f/dist/%d", "\"ac\"", 180000, 0, 0},
};

static TaskHandle_t s_task = nullptr;

// request (written by the main loop before notifying the task)
static float s_reqLat, s_reqLon;
static int s_reqRadius = 0;
static uint32_t s_reqHomeVer = 0;

// result (written by the task, read by the main loop once s_ready is set)
static AcReport* s_buf = nullptr;
static float s_bufDist[MAX_AIRCRAFT];
static int s_n = 0, s_total = 0, s_srcUsed = -1;
static char s_err[56] = "";
static uint32_t s_durMs = 0;
static volatile bool s_busy = false, s_ready = false, s_ok = false;

// status (main loop only)
static uint32_t s_nextMs = 0, s_lastStartMs = 0, s_lastOkMs = 0;
static int s_fetchedRadius = 0, s_shownSrc = -1, s_shownTotal = 0;
static bool s_lastFailed = false;
static char s_shownErr[56] = "";

static int wantedRadius() {
  // a little beyond the outer ring so planes don't pop in right at the edge
  int r = (int)ceilf(RadarView::rangeNm() * 1.25f) + 2;
  return constrain(r, 5, FEED_MAX_RADIUS_NM);
}

// ------------------------------------------------------------------ parsing (task side)
static void keepNearest(const AcReport& r) {
  float d, b;
  Geo::distBrg(s_reqLat, s_reqLon, r.lat, r.lon, d, b);
  int slot = s_n;
  if (s_n >= MAX_AIRCRAFT) {  // full: replace the farthest one if this is nearer
    int far = 0;
    for (int i = 1; i < s_n; i++)
      if (s_bufDist[i] > s_bufDist[far]) far = i;
    if (s_bufDist[far] <= d) return;
    slot = far;
  } else {
    s_n++;
  }
  s_buf[slot] = r;
  s_bufDist[slot] = d;
}

static void copyStr(char* dst, size_t n, JsonVariantConst v) {
  const char* s = v | "";
  strlcpy(dst, s, n);
  // the API pads callsigns with spaces
  for (int i = strlen(dst) - 1; i >= 0 && dst[i] == ' '; i--) dst[i] = 0;
}

static bool toReport(JsonObjectConst o, AcReport& r) {
  if (!o["lat"].is<float>() || !o["lon"].is<float>()) return false;  // no position yet
  r = AcReport();
  copyStr(r.hex, sizeof r.hex, o["hex"]);
  if (!r.hex[0]) return false;
  copyStr(r.flight, sizeof r.flight, o["flight"]);
  copyStr(r.reg, sizeof r.reg, o["r"]);
  copyStr(r.type, sizeof r.type, o["t"]);
  copyStr(r.desc, sizeof r.desc, o["desc"]);
  copyStr(r.op, sizeof r.op, o["ownOp"]);
  JsonVariantConst y = o["year"];
  r.year = y.is<int>() ? y.as<int>() : atoi(y | "0");

  JsonVariantConst alt = o["alt_baro"];
  if (alt.is<const char*>()) {
    r.ground = !strcmp(alt.as<const char*>(), "ground");
  } else if (alt.is<float>()) {
    r.hasAlt = true;
    r.alt = lroundf(alt.as<float>());
  }
  if (o["alt_geom"].is<float>()) {
    r.hasAltGeom = true;
    r.altGeom = lroundf(o["alt_geom"].as<float>());
  }
  if (!r.hasAlt && r.hasAltGeom && !r.ground) { r.hasAlt = true; r.alt = r.altGeom; }

  r.gs = o["gs"] | NAN;
  r.track = o["track"].is<float>() ? o["track"].as<float>() : (o["true_heading"] | NAN);
  JsonVariantConst vr = o["baro_rate"].is<float>() ? o["baro_rate"] : o["geom_rate"];
  if (vr.is<float>()) {
    r.hasBaroRate = true;
    r.baroRate = constrain(lroundf(vr.as<float>()), -32000, 32000);
  }
  copyStr(r.squawk, sizeof r.squawk, o["squawk"]);
  copyStr(r.cat, sizeof r.cat, o["category"]);
  const char* em = o["emergency"] | "none";
  r.emergency = em[0] && strcmp(em, "none") != 0;
  if (r.emergency) strlcpy(r.emergKind, em, sizeof r.emergKind);
  r.lat = o["lat"].as<float>();
  r.lon = o["lon"].as<float>();
  r.seen = o["seen"] | 0.0f;
  r.seenPos = o["seen_pos"] | r.seen;
  return r.seenPos <= STALE_POS_S;
}

// Wait for the next non-blank byte without consuming it. -1 on timeout.
static int peekNext(Stream& s, uint32_t timeoutMs) {
  uint32_t t0 = millis();
  for (;;) {
    int c = s.peek();
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == ',') { s.read(); continue; }
    if (c >= 0) return c;
    if (millis() - t0 > timeoutMs) return -1;
    delay(5);
  }
}

static bool fetchFrom(int idx) {
  Source& src = s_src[idx];
  char url[128];
  snprintf(url, sizeof url, src.fmt, s_reqLat, s_reqLon, s_reqRadius);

  WiFiClientSecure tls;
  tls.setInsecure();  // TODO: pin root CAs
  HTTPClient http;
  http.setTimeout(10000);
  http.setConnectTimeout(6000);
  http.useHTTP10(false);  // adsb.lol answers HTTP/1.0 with "426 Upgrade Required"
  http.setReuse(false);
  http.setUserAgent(USER_AGENT);
  if (!http.begin(tls, url)) {
    snprintf(s_err, sizeof s_err, "%s: bad URL", src.name);
    return false;
  }
  const char* hdrs[] = {"Transfer-Encoding", "Retry-After"};
  http.collectHeaders(hdrs, 2);
  int code = http.GET();
  if (code != 200) {
    if (code < 0) snprintf(s_err, sizeof s_err, "%s: no connection (%d)", src.name, code);
    else snprintf(s_err, sizeof s_err, "%s: HTTP %d", src.name, code);
    if (code == 401 || code == 403) src.blockedUntil = millis() + FEED_BLOCK_MS;
    else if (code == 429) {  // over quota: wait as long as the server asks (at least a minute)
      long wait = constrain(http.header("Retry-After").toInt(), 0L, 86400L);
      src.blockedUntil = millis() + max<uint32_t>(FEED_BUSY_BLOCK_MS, (uint32_t)wait * 1000UL);
    }
    http.end();
    return false;
  }

  // Read the "ac" array one aircraft at a time, so even a few hundred aircraft
  // only ever need memory for one of them.
  ReadBufferingStream raw(http.getStream(), 1024);
  raw.setTimeout(10000);
  ChunkDecodingStream dechunked(raw);  // HTTP/1.1 replies may arrive in chunks
  bool chunked = http.header("Transfer-Encoding").indexOf("chunked") >= 0;
  Stream& in = chunked ? (Stream&)dechunked : (Stream&)raw;
  in.setTimeout(10000);
  if (!in.find(src.listKey) || !in.find("[")) {
    snprintf(s_err, sizeof s_err, "%s: no aircraft list", src.name);
    http.end();
    return false;
  }

  JsonDocument filter;
  for (const char* k : {"hex", "flight", "r", "t", "desc", "ownOp", "year", "alt_baro", "alt_geom", "gs",
                        "track", "true_heading", "baro_rate", "geom_rate", "squawk", "category",
                        "emergency", "lat", "lon", "seen", "seen_pos"})
    filter[k] = true;

  s_n = 0;
  s_total = 0;
  JsonDocument doc;
  bool ok = true;
  for (;;) {
    int c = peekNext(in, 10000);
    if (c == ']') break;
    if (c != '{') {
      snprintf(s_err, sizeof s_err, "%s: reply cut off", src.name);
      ok = false;
      break;
    }
    DeserializationError e = deserializeJson(doc, in, DeserializationOption::Filter(filter));
    if (e) {
      snprintf(s_err, sizeof s_err, "%s: bad reply (%s)", src.name, e.c_str());
      ok = false;
      break;
    }
    s_total++;
    AcReport r;
    if (toReport(doc.as<JsonObjectConst>(), r)) keepNearest(r);
    if ((s_total & 15) == 0) vTaskDelay(1);
  }
  http.end();
  // a list cut off part-way is still worth showing if we got a good number of aircraft
  if (!ok && s_n < 5) return false;
  return true;
}

// ------------------------------------------------------------------ routes (selected aircraft only)
// adsb.lol's routeset is free (not metered). Routes are database guesses; "plausible" says how much to trust.
struct RouteEntry {
  char cs[9];
  char text[24];
  uint8_t state;
  bool plausible;
  uint32_t ms;
};
static RouteEntry s_routes[12];
static volatile bool s_jobRoute = false, s_routeReady = false;
static char s_rtCs[9], s_rtText[24];
static float s_rtLat, s_rtLon;
static uint8_t s_rtState;
static bool s_rtPlaus;

static void doRoute() {
  s_rtText[0] = 0;
  s_rtPlaus = false;
  s_rtState = ROUTE_FAILED;
  WiFiClientSecure tls;
  tls.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  http.setConnectTimeout(6000);
  http.useHTTP10(false);
  http.setReuse(false);
  http.setUserAgent(USER_AGENT);
  if (!http.begin(tls, "https://api.adsb.lol/api/0/routeset")) return;
  http.addHeader("Content-Type", "application/json");
  char body[120];
  snprintf(body, sizeof body, "{\"planes\":[{\"callsign\":\"%s\",\"lat\":%.4f,\"lng\":%.4f}]}", s_rtCs, s_rtLat,
           s_rtLon);
  int code = http.POST((uint8_t*)body, strlen(body));
  if (code != 200 && code != 201) {
    Serial.printf("[route] %s: HTTP %d\n", s_rtCs, code);
    http.end();
    return;
  }
  String reply = http.getString();  // small: one aircraft
  http.end();
  s_rtState = ROUTE_UNKNOWN;
  if (!reply.length()) { Serial.printf("[route] %s: no route known\n", s_rtCs); return; }
  JsonDocument filter;
  filter[0]["_airport_codes_iata"] = true;
  filter[0]["airport_codes"] = true;
  filter[0]["plausible"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, reply, DeserializationOption::Filter(filter))) return;
  JsonObjectConst o = doc[0];
  const char* codes = o["_airport_codes_iata"] | (o["airport_codes"] | "");
  if (!codes[0] || !strcasecmp(codes, "unknown")) return;
  strlcpy(s_rtText, codes, sizeof s_rtText);
  JsonVariantConst p = o["plausible"];
  s_rtPlaus = p.is<bool>() ? p.as<bool>() : p.is<int>() ? p.as<int>() != 0 : false;
  s_rtState = ROUTE_FOUND;
  Serial.printf("[route] %s: %s%s\n", s_rtCs, s_rtText, s_rtPlaus ? "" : " (not plausible)");
}

uint8_t route(const char* cs, float lat, float lon, const char** text, bool* plausible) {
  if (!cs || !cs[0]) return ROUTE_UNKNOWN;
  RouteEntry* e = nullptr;
  RouteEntry* oldest = &s_routes[0];
  for (auto& r : s_routes) {
    if (r.state && !strcmp(r.cs, cs)) { e = &r; break; }
    if (!r.state || (oldest->state && r.ms < oldest->ms)) oldest = &r;
  }
  if (e && e->state == ROUTE_FAILED && millis() - e->ms > 60000) e->state = ROUTE_PENDING;  // retry
  if (!e) {
    e = oldest;
    memset(e, 0, sizeof *e);
    strlcpy(e->cs, cs, sizeof e->cs);
    e->state = ROUTE_PENDING;
    e->ms = millis();
  }
  if (e->state == ROUTE_PENDING && !s_jobRoute) {  // remember where the aircraft is for the request
    s_rtLat = lat;
    s_rtLon = lon;
  }
  if (text) *text = e->text;
  if (plausible) *plausible = e->plausible;
  return e->state;
}

// ------------------------------------------------------------------ photos (planespotters.net)
// Terms: credit the photographer next to the photo, give an obvious one-step link back (we show a
// QR code), identify ourselves with a contact in the User-Agent, cache API JSON at most 24 h, and keep
// the image only in memory while it is on screen.
struct PhotoEntry {
  char hex[8];
  uint8_t state;
  bool haveJson;
  char src[168], link[136], by[48];
  uint16_t w, h;
  uint32_t jsonMs;
};
static PhotoEntry s_photos[6];
static volatile bool s_jobPhoto = false, s_photoReady = false;
static int s_phIdx = -1;
static uint8_t s_phResult = PHOTO_FAILED;
static uint8_t* s_img = nullptr;  // the one image on screen (PSRAM)
static uint16_t* s_pix = nullptr;  // decoded + scaled photo, RGB565 (PSRAM)
static int s_pw = 0, s_ph = 0;
static char s_imgHex[8] = "";
static constexpr size_t IMG_MAX = 64 * 1024;

// Collects an HTTP body into the PSRAM image buffer (HTTPClient::writeToStream handles chunking).
class BufStream : public Stream {
 public:
  size_t len = 0;
  bool overflow = false;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* b, size_t n) override {
    if (len + n > IMG_MAX) { overflow = true; return 0; }
    memcpy(s_img + len, b, n);
    len += n;
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

static void photoHttp(HTTPClient& http) {
  http.setTimeout(10000);
  http.setConnectTimeout(6000);
  http.useHTTP10(false);
  http.setReuse(false);
  http.setUserAgent(PHOTO_USER_AGENT);
}

static void doPhoto() {
  PhotoEntry& e = s_photos[s_phIdx];
  s_phResult = PHOTO_FAILED;
  if (!e.haveJson || millis() - e.jsonMs > 24UL * 3600 * 1000) {
    WiFiClientSecure tls;
    tls.setInsecure();
    HTTPClient http;
    photoHttp(http);
    char url[96];
    snprintf(url, sizeof url, "https://api.planespotters.net/pub/photos/hex/%s", e.hex);
    if (!http.begin(tls, url)) return;
    int code = http.GET();
    if (code != 200) {
      Serial.printf("[photo] %s: API HTTP %d\n", e.hex, code);
      http.end();
      return;
    }
    String reply = http.getString();
    http.end();
    JsonDocument filter;
    filter["photos"][0]["thumbnail"]["src"] = true;
    filter["photos"][0]["thumbnail"]["size"] = true;
    filter["photos"][0]["link"] = true;
    filter["photos"][0]["photographer"] = true;
    JsonDocument doc;
    if (deserializeJson(doc, reply, DeserializationOption::Filter(filter))) return;
    e.haveJson = true;
    e.jsonMs = millis();
    JsonObjectConst p = doc["photos"][0];
    if (p.isNull() || !p["thumbnail"]["src"].is<const char*>()) {
      e.src[0] = 0;
    } else {
      strlcpy(e.src, p["thumbnail"]["src"] | "", sizeof e.src);
      strlcpy(e.link, p["link"] | "", sizeof e.link);
      strlcpy(e.by, p["photographer"] | "", sizeof e.by);
      e.w = p["thumbnail"]["size"]["width"] | 200;
      e.h = p["thumbnail"]["size"]["height"] | 133;
    }
  }
  if (!e.src[0]) { s_phResult = PHOTO_NOPHOTO; Serial.printf("[photo] %s: no photo\n", e.hex); return; }

  if (!s_img) s_img = (uint8_t*)ps_malloc(IMG_MAX);
  if (!s_img) return;
  WiFiClientSecure tls;
  tls.setInsecure();
  HTTPClient http;
  photoHttp(http);
  if (!http.begin(tls, e.src)) return;  // image URL used unchanged, as the terms require
  http.addHeader("Accept", "image/jpeg");
  const char* ihdrs[] = {"Content-Type"};
  http.collectHeaders(ihdrs, 1);
  int code = http.GET();
  if (code != 200) {
    Serial.printf("[photo] %s: image HTTP %d\n", e.hex, code);
    http.end();
    return;
  }
  s_imgHex[0] = 0;
  BufStream out;
  http.writeToStream(&out);
  http.end();
  if (out.overflow || out.len < 100) { Serial.printf("[photo] %s: bad image (%u B)\n", e.hex, (unsigned)out.len); return; }

  // Planespotters thumbnails are progressive JPEGs: decode with stb_image, then scale to fit the frame.
  uint32_t t0 = millis();
  int w = 0, h = 0, n = 0;
  uint8_t* rgb = stbi_load_from_memory(s_img, out.len, &w, &h, &n, 3);
  if (!rgb) { Serial.printf("[photo] %s: decode failed (%s)\n", e.hex, stbi_failure_reason()); return; }
  float sc = min(PHOTO_W / (float)w, PHOTO_H / (float)h);
  int pw = max(1, (int)lroundf(w * sc)), ph = max(1, (int)lroundf(h * sc));
  if (!s_pix) s_pix = (uint16_t*)ps_malloc(PHOTO_W * PHOTO_H * 2);
  if (!s_pix) { stbi_image_free(rgb); return; }
  for (int y = 0; y < ph; y++) {  // bilinear scaling
    float fy = (y + 0.5f) / sc - 0.5f;
    int y0 = constrain((int)fy, 0, h - 1), y1 = min(y0 + 1, h - 1);
    float wy = constrain(fy - y0, 0.0f, 1.0f);
    for (int x = 0; x < pw; x++) {
      float fx = (x + 0.5f) / sc - 0.5f;
      int x0 = constrain((int)fx, 0, w - 1), x1 = min(x0 + 1, w - 1);
      float wx = constrain(fx - x0, 0.0f, 1.0f);
      uint8_t c[3];
      for (int k = 0; k < 3; k++) {
        float a = rgb[(y0 * w + x0) * 3 + k] * (1 - wx) + rgb[(y0 * w + x1) * 3 + k] * wx;
        float b = rgb[(y1 * w + x0) * 3 + k] * (1 - wx) + rgb[(y1 * w + x1) * 3 + k] * wx;
        c[k] = (uint8_t)(a * (1 - wy) + b * wy + 0.5f);
      }
      s_pix[y * pw + x] = lgfx::color565(c[0], c[1], c[2]);
    }
  }
  stbi_image_free(rgb);
  s_pw = pw;
  s_ph = ph;
  strlcpy(s_imgHex, e.hex, sizeof s_imgHex);
  s_phResult = PHOTO_READY;
  Serial.printf("[photo] %s: %dx%d -> %dx%d, %u bytes, decoded in %lu ms, by %s\n", e.hex, w, h, pw, ph,
                (unsigned)out.len, (unsigned long)(millis() - t0), e.by);
}

uint8_t photo(const char* hex, PhotoInfo* info) {
  if (!hex || !hex[0] || hex[0] == '~') return PHOTO_NOPHOTO;  // non-ICAO targets have no photos
  PhotoEntry* e = nullptr;
  PhotoEntry* oldest = &s_photos[0];
  for (auto& p : s_photos) {
    if (p.state && !strcmp(p.hex, hex)) { e = &p; break; }
    if (!p.state || (oldest->state && p.jsonMs < oldest->jsonMs)) oldest = &p;
  }
  if (!e) {
    if (s_jobPhoto && oldest == &s_photos[s_phIdx]) return PHOTO_PENDING;  // busy slot, ask again later
    e = oldest;
    memset(e, 0, sizeof *e);
    strlcpy(e->hex, hex, sizeof e->hex);
    e->state = PHOTO_PENDING;
  }
  // image no longer in memory (released, or another aircraft's took its place): fetch it again
  if (e->state == PHOTO_READY && strcmp(s_imgHex, hex) != 0) e->state = PHOTO_PENDING;
  if (e->state == PHOTO_FAILED && millis() - e->jsonMs > 60000) e->state = PHOTO_PENDING;
  if (info && e->state == PHOTO_READY) {
    info->pix = s_pix;
    info->w = s_pw;
    info->h = s_ph;
    info->by = e->by;
    info->link = e->link;
  }
  return e->state;
}

void releasePhoto() {
  if (s_jobPhoto) return;  // the task is still writing it; it will be replaced next time
  s_imgHex[0] = 0;
  s_pw = s_ph = 0;
}

static void taskMain(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (s_jobPhoto) {
      doPhoto();
      s_photoReady = true;
      s_busy = false;
      continue;
    }
    if (s_jobRoute) {
      doRoute();
      s_routeReady = true;
      s_busy = false;
      continue;
    }
    uint32_t t0 = millis();
    s_err[0] = 0;
    s_ok = false;
    bool tried = false;
    for (int i = 0; i < SRC_COUNT && !s_ok; i++) {
      Source& s = s_src[i];
      if (s.blockedUntil && (int32_t)(millis() - s.blockedUntil) < 0) continue;
      if (s.minGapMs && s.lastTryMs && millis() - s.lastTryMs < s.minGapMs) continue;
      s.blockedUntil = 0;
      s.lastTryMs = millis();
      if (tried) delay(1100);  // keep to ~1 request per second overall
      tried = true;
      if (fetchFrom(i)) {
        s_ok = true;
        s_srcUsed = i;
      } else {
        Serial.printf("[feed] %s\n", s_err);
      }
    }
    if (!tried) strlcpy(s_err, "All data sources paused", sizeof s_err);
    if (s_ok) s_err[0] = 0;
    s_durMs = millis() - t0;
    s_ready = true;
    s_busy = false;
  }
}

// ------------------------------------------------------------------ main loop side
void begin() {
  s_buf = (AcReport*)ps_calloc(MAX_AIRCRAFT, sizeof(AcReport));
  if (!s_buf) s_buf = (AcReport*)calloc(MAX_AIRCRAFT, sizeof(AcReport));
  xTaskCreatePinnedToCore(taskMain, "feed", 12288, nullptr, 1, &s_task, 0);
}

static void apply(uint32_t now) {
  s_ready = false;
  s_lastFailed = !s_ok;
  strlcpy(s_shownErr, s_err, sizeof s_shownErr);
  if (s_reqHomeVer != Settings::homeVersion()) return;  // home moved while fetching
  if (!s_ok) return;
  s_lastOkMs = now;
  s_shownSrc = s_srcUsed;
  s_shownTotal = s_total;
  s_fetchedRadius = s_reqRadius;
  AircraftStore::beginBatch();
  for (int i = 0; i < s_n; i++) AircraftStore::put(s_buf[i], now);
  AircraftStore::endBatch(now);
  Serial.printf("[feed] %s: %d aircraft within %d nm, kept %d (%lu ms)\n", s_src[s_srcUsed].name, s_total,
                s_reqRadius, s_n, (unsigned long)s_durMs);
}

void loop(uint32_t now) {
#if SIM_ENABLED
  return;
#endif
  if (!s_task || !s_buf) return;
  if (s_ready) apply(now);
  if (s_routeReady) {
    s_routeReady = false;
    s_jobRoute = false;
    for (auto& r : s_routes)
      if (r.state == ROUTE_PENDING && !strcmp(r.cs, s_rtCs)) {
        r.state = s_rtState;
        strlcpy(r.text, s_rtText, sizeof r.text);
        r.plausible = s_rtPlaus;
        r.ms = now;
      }
  }
  if (s_photoReady) {
    s_photoReady = false;
    s_jobPhoto = false;
    PhotoEntry& e = s_photos[s_phIdx];
    e.state = s_phResult;
    if (s_phResult == PHOTO_FAILED) e.jsonMs = now;  // retry after a minute
  }
  if (s_busy || !Net::online()) return;
  // a photo or route someone is looking at goes ahead of the next poll
  if (now - s_lastStartMs >= 1100) {
    for (int i = 0; i < (int)(sizeof s_photos / sizeof s_photos[0]); i++)
      if (s_photos[i].state == PHOTO_PENDING) {
        s_photos[i].state = PHOTO_LOADING;
        s_phIdx = i;
        s_jobPhoto = true;
        s_busy = true;
        s_lastStartMs = now;
        xTaskNotifyGive(s_task);
        return;
      }
  }
  if (!s_jobRoute && now - s_lastStartMs >= 1100) {
    for (auto& r : s_routes)
      if (r.state == ROUTE_PENDING) {
        strlcpy(s_rtCs, r.cs, sizeof s_rtCs);
        s_jobRoute = true;
        s_busy = true;
        s_lastStartMs = now;
        xTaskNotifyGive(s_task);
        return;
      }
  }
  if (!g_set.hasHome) return;
  if ((int32_t)(now - s_nextMs) < 0) return;
  if (s_lastStartMs && now - s_lastStartMs < FEED_MIN_GAP_MS) return;

  s_reqLat = g_set.homeLat;
  s_reqLon = g_set.homeLon;
  s_reqRadius = wantedRadius();
  s_reqHomeVer = Settings::homeVersion();
  s_lastStartMs = now;
  // after a failure, wait a little longer so we don't hammer a struggling service
  uint32_t every = max<uint32_t>(g_set.refreshSec, MIN_REFRESH_S) * 1000UL;
  s_nextMs = now + (s_lastFailed ? max<uint32_t>(every, 20000) : every);
  s_busy = true;
  xTaskNotifyGive(s_task);
}

void rangeChanged(uint32_t now) {
  if (wantedRadius() == s_fetchedRadius) return;
  s_nextMs = max(now + FEED_RANGE_DEBOUNCE_MS, s_lastStartMs + FEED_MIN_GAP_MS);
}

void homeChanged() {
  AircraftStore::clear();
  s_fetchedRadius = 0;
  s_nextMs = millis();
}

bool everOk() { return s_lastOkMs != 0; }
uint32_t lastOkMs() { return s_lastOkMs; }
bool lastFailed() { return s_lastFailed; }
const char* sourceName() { return s_shownSrc >= 0 ? s_src[s_shownSrc].name : "-"; }
const char* lastError() { return s_shownErr; }
int lastTotal() { return s_shownTotal; }
int lastRadius() { return s_fetchedRadius; }
}  // namespace Feed
