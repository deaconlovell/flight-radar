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

static bool httpGetJson(const String& url, bool https, JsonDocument& doc, JsonDocument& filter) {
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
  if (!ok) { strlcpy(s_err, "Bad request", sizeof s_err); return false; }
  http.addHeader("Accept-Language", "en");
  int code = http.GET();
  if (code != 200) {
    snprintf(s_err, sizeof s_err, code < 0 ? "No connection (%d)" : "Server error %d", code);
    http.end();
    return false;
  }
  DeserializationError e = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (e) { snprintf(s_err, sizeof s_err, "Bad reply (%s)", e.c_str()); return false; }
  return true;
}

static void doSearch() {
  nominatimPace();
  String url = "https://nominatim.openstreetmap.org/search?format=jsonv2&limit=5&q=" + urlEncode(s_query);
  JsonDocument filter;
  filter[0]["lat"] = true;
  filter[0]["lon"] = true;
  filter[0]["display_name"] = true;
  JsonDocument doc;
  if (!httpGetJson(url, true, doc, filter)) { s_status = Status::Error; return; }
  s_count = 0;
  for (JsonObject o : doc.as<JsonArray>()) {
    if (s_count >= 5) break;
    Place& p = s_places[s_count];
    p.lat = atof(o["lat"] | "0");
    p.lon = atof(o["lon"] | "0");
    shortName(o["display_name"] | "?", p.name, sizeof p.name);
    s_count++;
  }
  if (!s_count) { strlcpy(s_err, "No matches found", sizeof s_err); s_status = Status::Error; return; }
  s_status = Status::Done;
}

static void doReverse() {
  nominatimPace();
  char url[160];
  snprintf(url, sizeof url,
           "https://nominatim.openstreetmap.org/reverse?format=jsonv2&zoom=12&lat=%.5f&lon=%.5f",
           s_qLat, s_qLon);
  JsonDocument filter;
  filter["display_name"] = true;
  JsonDocument doc;
  s_count = 1;
  Place& p = s_places[0];
  p.lat = s_qLat;
  p.lon = s_qLon;
  if (!httpGetJson(url, true, doc, filter) || !doc["display_name"].is<const char*>()) {
    snprintf(p.name, sizeof p.name, "%.4f, %.4f", s_qLat, s_qLon);  // still usable
  } else {
    shortName(doc["display_name"], p.name, sizeof p.name);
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
