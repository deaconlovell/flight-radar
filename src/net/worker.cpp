#include "worker.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "config.h"

namespace Worker {
static TaskHandle_t s_task = nullptr;
static volatile Status s_status = Status::Idle;
static volatile Job s_job = Job::None;
static volatile uint32_t s_id = 0;
static char s_query[100];
static float s_qLat, s_qLon;
static Place s_places[5];
static int s_count = 0;
static char s_err[64] = "";
static uint32_t s_lastNominatimMs = 0;
static int s_lastCode = 0;

static String urlEncode(const char* s) {
  String o;
  char b[4];
  for (; *s; s++) {
    unsigned char c = *s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
    else if (c == ' ') o += '+';
    else { snprintf(b, sizeof b, "%%%02X", c); o += b; }
  }
  return o;
}

// "Chicago, Cook County, Illinois, United States" -> first `parts` comma-separated pieces
static void shortName(const char* full, char* out, size_t n, int parts = 3) {
  int commas = 0;
  size_t i = 0;
  for (; full[i] && i < n - 1; i++) {
    if (full[i] == ',' && ++commas >= parts) break;
    out[i] = full[i];
  }
  out[i] = 0;
}

static void nominatimPace() {  // policy: max 1 request per second
  uint32_t since = millis() - s_lastNominatimMs;
  if (s_lastNominatimMs && since < 1100) delay(1100 - since);
  s_lastNominatimMs = millis();
}

static bool httpGetJsonOnce(const String& url, bool https, JsonDocument& doc, JsonDocument& filter) {
  WiFiClientSecure tls;
  WiFiClient plain;
  HTTPClient http;
  http.setTimeout(8000);
  http.setConnectTimeout(6000);
  http.useHTTP10(true);  // no chunked encoding, so we can parse straight from the stream
  http.setUserAgent(USER_AGENT);
  bool ok;
  if (https) {
    tls.setInsecure();  // TODO: pin root CAs
    ok = http.begin(tls, url);
  } else {
    ok = http.begin(plain, url);
  }
  if (!ok) { strlcpy(s_err, "Bad request", sizeof s_err); s_lastCode = -100; return false; }
  http.addHeader("Accept-Language", "en");
  int code = http.GET();
  s_lastCode = code;
  if (code != 200) {
    if (code < 0) strlcpy(s_err, "Can't reach the map service - try again", sizeof s_err);
    else if (code == 429 || code == 503) strlcpy(s_err, "Map service busy - wait a minute, retry", sizeof s_err);
    else snprintf(s_err, sizeof s_err, "Map service error %d", code);
    http.end();
    return false;
  }
  DeserializationError e = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (e) { snprintf(s_err, sizeof s_err, "Bad reply (%s)", e.c_str()); return false; }
  return true;
}

// One automatic retry when the connection itself failed (TLS hiccup, DNS, dropped socket).
static bool httpGetJson(const String& url, bool https, JsonDocument& doc, JsonDocument& filter,
                        bool paced = false) {
  if (httpGetJsonOnce(url, https, doc, filter)) return true;
  if (s_lastCode >= 0 && s_lastCode != 503) return false;
  Serial.printf("[worker] request failed (%d), retrying once\n", s_lastCode);
  delay(1500);
  if (paced) nominatimPace();
  doc.clear();
  s_err[0] = 0;
  return httpGetJsonOnce(url, https, doc, filter);
}

// Build a readable name from Nominatim's address parts: "123 Main St, Springfield, Illinois".
static void placeName(JsonObjectConst a, const char* display, char* out, size_t n) {
  const char* num = a["house_number"] | "";
  const char* road = a["road"] | "";
  const char* town = a["city"] | (a["town"] | (a["village"] | (a["hamlet"] | (a["suburb"] | (a["county"] | "")))));
  const char* state = a["state"] | (a["country"] | "");
  char street[48] = "";
  if (*road) {
    if (*num) snprintf(street, sizeof street, "%s %s", num, road);
    else strlcpy(street, road, sizeof street);
  }
  String s;
  const char* parts[] = {street, town, state};
  for (const char* part : parts) {
    if (!*part) continue;
    if (s.length()) s += ", ";
    s += part;
  }
  if (s.length()) strlcpy(out, s.c_str(), n);
  else shortName(display, out, n);
}

static bool searchOnce(const String& q) {
  nominatimPace();
  String url = "https://nominatim.openstreetmap.org/search?format=jsonv2&addressdetails=1&limit=5&q=" +
               urlEncode(q.c_str());
  JsonDocument filter;
  filter[0]["lat"] = true;
  filter[0]["lon"] = true;
  filter[0]["display_name"] = true;
  filter[0]["address"] = true;
  JsonDocument doc;
  if (!httpGetJson(url, true, doc, filter, true)) return false;
  s_count = 0;
  for (JsonObjectConst o : doc.as<JsonArrayConst>()) {
    if (s_count >= 5) break;
    Place& p = s_places[s_count];
    p.lat = atof(o["lat"] | "0");
    p.lon = atof(o["lon"] | "0");
    placeName(o["address"], o["display_name"] | "?", p.name, sizeof p.name);
    s_count++;
  }
  return true;
}

// Fallback when a full street address finds nothing: drop apartment/unit parts and ZIP codes.
static String simplifyQuery(const String& q) {
  String out;
  int start = 0;
  while (start <= (int)q.length()) {
    int comma = q.indexOf(',', start);
    if (comma < 0) comma = q.length();
    String part = q.substring(start, comma);
    part.trim();
    String lower = part;
    lower.toLowerCase();
    bool unit = lower.startsWith("apt") || lower.startsWith("unit") || lower.startsWith("suite") ||
                lower.startsWith("ste ") || lower.startsWith("#") || lower.startsWith("lot ");
    if (!unit && part.length()) {
      String cleaned;
      int ws = 0;
      while (ws <= (int)part.length()) {
        int sp = part.indexOf(' ', ws);
        if (sp < 0) sp = part.length();
        String tok = part.substring(ws, sp);
        bool zip = tok.length() >= 5 && isdigit((unsigned char)tok[0]) && isdigit((unsigned char)tok[4]) &&
                   (tok.length() == 5 || (tok.length() == 10 && tok[5] == '-'));
        if (tok.length() && !zip) {
          if (cleaned.length()) cleaned += ' ';
          cleaned += tok;
        }
        ws = sp + 1;
      }
      if (cleaned.length()) {
        if (out.length()) out += ", ";
        out += cleaned;
      }
    }
    start = comma + 1;
  }
  return out;
}

static void doSearch() {
  String q = s_query;
  q.trim();
  s_count = 0;
  bool ok = searchOnce(q);
  if (ok && !s_count) {  // 1st fallback: without unit / ZIP
    String simple = simplifyQuery(q);
    if (simple.length() && simple != q) {
      Serial.printf("[worker] no match, retry as '%s'\n", simple.c_str());
      q = simple;
      ok = searchOnce(q);
    }
  }
  if (ok && !s_count) {  // 2nd fallback: drop the street line, find the town at least
    int comma = q.indexOf(',');
    if (comma > 0 && comma < (int)q.length() - 1) {
      String town = q.substring(comma + 1);
      town.trim();
      Serial.printf("[worker] no match, retry as '%s'\n", town.c_str());
      ok = searchOnce(town);
    }
  }
  if (!ok) { s_status = Status::Error; return; }
  if (!s_count) {
    strlcpy(s_err, "No matches - try: street, city, state", sizeof s_err);
    s_status = Status::Error;
    return;
  }
  s_status = Status::Done;
}

static void doReverse() {
  nominatimPace();
  char url[180];
  snprintf(url, sizeof url,
           "https://nominatim.openstreetmap.org/reverse?format=jsonv2&addressdetails=1&zoom=12&lat=%.5f&lon=%.5f",
           s_qLat, s_qLon);
  JsonDocument filter;
  filter["display_name"] = true;
  filter["address"] = true;
  JsonDocument doc;
  s_count = 1;
  Place& p = s_places[0];
  p.lat = s_qLat;
  p.lon = s_qLon;
  if (!httpGetJson(url, true, doc, filter, true) || !doc["display_name"].is<const char*>()) {
    snprintf(p.name, sizeof p.name, "%.4f, %.4f", s_qLat, s_qLon);  // still usable
  } else {
    placeName(doc["address"], doc["display_name"], p.name, sizeof p.name);
  }
  s_status = Status::Done;
}

static void doIp() {
  JsonDocument filter;
  filter["status"] = true;
  filter["lat"] = true;
  filter["lon"] = true;
  filter["city"] = true;
  filter["regionName"] = true;
  JsonDocument doc;
  // ip-api.com free tier is HTTP only and non-commercial
  if (!httpGetJson("http://ip-api.com/json/?fields=status,lat,lon,city,regionName", false, doc, filter) ||
      strcmp(doc["status"] | "", "success") != 0) {
    if (!s_err[0]) strlcpy(s_err, "Location service unavailable", sizeof s_err);
    s_status = Status::Error;
    return;
  }
  Place& p = s_places[0];
  p.lat = doc["lat"] | 0.0f;
  p.lon = doc["lon"] | 0.0f;
  snprintf(p.name, sizeof p.name, "near %s, %s", (const char*)(doc["city"] | "?"),
           (const char*)(doc["regionName"] | ""));
  s_count = 1;
  s_status = Status::Done;
}

static void taskMain(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    s_err[0] = 0;
    if (WiFi.status() != WL_CONNECTED) {
      strlcpy(s_err, "Not connected to the internet", sizeof s_err);
      s_status = Status::Error;
      continue;
    }
    uint32_t t0 = millis();
    switch (s_job) {
      case Job::Search: doSearch(); break;
      case Job::Reverse: doReverse(); break;
      case Job::IpLocate: doIp(); break;
      default: s_status = Status::Idle; break;
    }
    Serial.printf("[worker] job %u done in %lu ms: %s (%d results) %s\n", (unsigned)s_job,
                  (unsigned long)(millis() - t0), s_status == Status::Done ? "ok" : "error", s_count, s_err);
  }
}

void begin() {
  xTaskCreatePinnedToCore(taskMain, "networker", 12288, nullptr, 1, &s_task, 0);
}

bool start(Job job, const char* query, float lat, float lon) {
  if (s_status == Status::Busy || !s_task) return false;
  s_job = job;
  strlcpy(s_query, query ? query : "", sizeof s_query);
  s_qLat = lat;
  s_qLon = lon;
  s_count = 0;
  s_id++;
  s_status = Status::Busy;
  xTaskNotifyGive(s_task);
  return true;
}

Status status() { return s_status; }
Job job() { return s_job; }
uint32_t jobId() { return s_id; }
const char* error() { return s_err; }
int count() { return s_status == Status::Done ? s_count : 0; }
const Place& place(int i) { return s_places[constrain(i, 0, 4)]; }
}  // namespace Worker
