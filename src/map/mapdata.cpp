#include "mapdata.h"
#include <LittleFS.h>
#include <esp32-hal-psram.h>
#include "settings/settings.h"

namespace MapData {
static const char* PATH = "/map.bin";
static constexpr int MAX_POINTS = 60000, MAX_LINES = 6000, MAX_AIRPORTS = 300;

static bool s_fs = false, s_present = false, s_loaded = false;
static uint32_t s_version = 0, s_homeVer = 0xFFFFFFFF;
static uint32_t s_unitsPerDeg = 0, s_chunkCount = 0, s_chunkOff = 0, s_aptCount = 0, s_aptOff = 0;
static size_t s_fileSize = 0;

static int16_t* s_pts = nullptr;
static Line* s_lines = nullptr;
static Airport* s_apts = nullptr;
static int s_nPts = 0, s_nLines = 0, s_nApts = 0;

#pragma pack(push, 1)
struct Header {
  char magic[4];
  uint16_t version, layers;
  uint32_t unitsPerDeg;
  int32_t minLat, minLon, maxLat, maxLon;
  uint32_t chunkCount, chunkOff, aptCount, aptOff;
};
struct ChunkHdr {
  uint8_t layer, pad;
  uint16_t n;
  int32_t minLat, minLon, maxLat, maxLon;
  uint16_t dataLen;
};
struct AptHdr {
  int32_t lat, lon;
  uint8_t size;
  char icao[4], iata[3];
  uint8_t nameLen;
};
#pragma pack(pop)

void begin() {
  s_fs = LittleFS.begin(false);
  if (!s_fs) { Serial.println("[map] no LittleFS (upload it with: pio run -t uploadfs)"); return; }
  File f = LittleFS.open(PATH, "r");
  if (!f) { Serial.println("[map] map.bin missing (pio run -t uploadfs)"); return; }
  Header h;
  s_fileSize = f.size();
  if (f.read((uint8_t*)&h, sizeof h) != sizeof h || memcmp(h.magic, "FRM1", 4) || h.version != 1 || !h.unitsPerDeg) {
    Serial.println("[map] map.bin is not a version-1 map pack");
    return;
  }
  s_unitsPerDeg = h.unitsPerDeg;
  s_chunkCount = h.chunkCount;
  s_chunkOff = h.chunkOff;
  s_aptCount = h.aptCount;
  s_aptOff = h.aptOff;
  s_present = true;
  Serial.printf("[map] pack: %u chunks, %u airports, %u KB\n", (unsigned)s_chunkCount, (unsigned)s_aptCount,
                (unsigned)(s_fileSize / 1024));
}

static uint32_t readVar(const uint8_t*& p, const uint8_t* end) {
  uint32_t v = 0;
  int sh = 0;
  while (p < end) {
    uint8_t b = *p++;
    v |= (uint32_t)(b & 0x7F) << sh;
    if (!(b & 0x80)) break;
    sh += 7;
  }
  return v;
}
static int32_t unzz(uint32_t v) { return (int32_t)(v >> 1) ^ -(int32_t)(v & 1); }

static void load() {
  s_loaded = false;
  s_nPts = s_nLines = s_nApts = 0;
  if (!s_present || !g_set.hasHome) return;
  if (!s_pts) s_pts = (int16_t*)ps_malloc(MAX_POINTS * 4);
  if (!s_lines) s_lines = (Line*)ps_malloc(MAX_LINES * sizeof(Line));
  if (!s_apts) s_apts = (Airport*)ps_malloc(MAX_AIRPORTS * sizeof(Airport));
  if (!s_pts || !s_lines || !s_apts) { Serial.println("[map] out of PSRAM"); return; }
  File f = LittleFS.open(PATH, "r");
  if (!f) return;
  uint32_t t0 = millis();

  const float lat0 = g_set.homeLat, lon0 = g_set.homeLon;
  const float cosLat = max(0.05f, cosf(lat0 * DEG_TO_RAD));
  const float U = s_unitsPerDeg;
  const int32_t qLat = lroundf(lat0 * U), qLon = lroundf(lon0 * U);
  const int32_t dLat = lroundf(MAP_LOAD_RADIUS_NM / 60.0f * U), dLon = lroundf(MAP_LOAD_RADIUS_NM / (60.0f * cosLat) * U);
  // quantized degrees -> map units (east/north nm * MAP_UNITS_PER_NM)
  const float kY = 60.0f * MAP_UNITS_PER_NM / U, kX = kY * cosLat;
  const int32_t lim = MAP_LOAD_RADIUS_NM * MAP_UNITS_PER_NM * 2;  // keep int16 safe
  auto toX = [&](int32_t qlon) { return (int16_t)constrain(lroundf((qlon - qLon) * kX), -lim, lim); };
  auto toY = [&](int32_t qlat) { return (int16_t)constrain(lroundf((qlat - qLat) * kY), -lim, lim); };

  static uint8_t buf[2048];
  f.seek(s_chunkOff);
  bool full = false;
  for (uint32_t c = 0; c < s_chunkCount && !full; c++) {
    ChunkHdr ch;
    if (f.read((uint8_t*)&ch, sizeof ch) != sizeof ch) break;
    bool near = ch.maxLat >= qLat - dLat && ch.minLat <= qLat + dLat && ch.maxLon >= qLon - dLon &&
                ch.minLon <= qLon + dLon;
    if (!near || ch.dataLen > sizeof buf) { f.seek(ch.dataLen, SeekCur); continue; }
    if (f.read(buf, ch.dataLen) != ch.dataLen) break;
    if (s_nLines >= MAX_LINES || s_nPts + ch.n > MAX_POINTS) { full = true; break; }
    const uint8_t* p = buf;
    const uint8_t* end = buf + ch.dataLen;
    int32_t la = ch.minLat, lo = ch.minLon;
    Line& L = s_lines[s_nLines++];
    L.layer = ch.layer;
    L.first = s_nPts;
    L.n = ch.n;
    for (int i = 0; i < ch.n; i++) {
      la += unzz(readVar(p, end));
      lo += unzz(readVar(p, end));
      s_pts[s_nPts * 2] = toX(lo);
      s_pts[s_nPts * 2 + 1] = toY(la);
      s_nPts++;
    }
  }

  f.seek(s_aptOff);
  const float r2 = (float)MAP_LOAD_RADIUS_NM * MAP_UNITS_PER_NM * MAP_LOAD_RADIUS_NM * MAP_UNITS_PER_NM;
  for (uint32_t i = 0; i < s_aptCount && s_nApts < MAX_AIRPORTS; i++) {
    AptHdr a;
    if (f.read((uint8_t*)&a, sizeof a) != sizeof a) break;
    char name[64];
    if (f.read((uint8_t*)name, a.nameLen) != a.nameLen) break;
    name[min<int>(a.nameLen, sizeof name - 1)] = 0;
    if (abs(a.lat - qLat) > dLat || abs(a.lon - qLon) > dLon) continue;
    Airport& ap = s_apts[s_nApts];
    ap.x = toX(a.lon);
    ap.y = toY(a.lat);
    if ((float)ap.x * ap.x + (float)ap.y * ap.y > r2) continue;
    ap.size = a.size;
    const char* code = a.iata[0] ? a.iata : a.icao;
    int cl = a.iata[0] ? 3 : 4;
    memset(ap.code, 0, sizeof ap.code);
    for (int k = 0; k < cl && code[k] && code[k] != ' '; k++) ap.code[k] = code[k];
    strlcpy(ap.name, name, sizeof ap.name);
    s_nApts++;
  }
  f.close();
  s_loaded = true;
  s_version++;
  Serial.printf("[map] loaded %d lines, %d points, %d airports within %d nm%s (%lu ms)\n", s_nLines, s_nPts,
                s_nApts, MAP_LOAD_RADIUS_NM, full ? " (memory full, trimmed)" : "",
                (unsigned long)(millis() - t0));
}

void loop() {
  uint32_t hv = Settings::homeVersion() ^ (g_set.hasHome ? 0x80000000u : 0);
  if (hv == s_homeVer) return;
  s_homeVer = hv;
  load();
}

bool present() { return s_present; }
bool loaded() { return s_loaded; }
uint32_t version() { return s_version; }
int lineCount() { return s_loaded ? s_nLines : 0; }
const Line& line(int i) { return s_lines[i]; }
const int16_t* points() { return s_pts; }
int airportCount() { return s_loaded ? s_nApts : 0; }
const Airport& airport(int i) { return s_apts[i]; }

const Airport* nearestAirport(float* distNm) {
  const Airport* best = nullptr;
  float bd = 1e30f;
  for (int i = 0; i < airportCount(); i++) {
    float d = (float)s_apts[i].x * s_apts[i].x + (float)s_apts[i].y * s_apts[i].y;
    if (d < bd) { bd = d; best = &s_apts[i]; }
  }
  if (best && distNm) *distNm = sqrtf(bd) / MAP_UNITS_PER_NM;
  return best;
}

String status() {
  if (!s_fs || !s_present) return "not installed";
  if (!g_set.hasHome) return "no location";
  if (!s_loaded) return "loading";
  return String(s_nLines) + " lines, " + s_nApts + " airports";
}
}  // namespace MapData
