#include "web.h"
#include <WebServer.h>
#include <WiFi.h>
#include <Update.h>
#include <ArduinoJson.h>
#include <vector>
#include "config.h"
#include "index_html.h"
#include "net/net.h"
#include "net/feed.h"
#include "net/worker.h"
#include "settings/settings.h"
#include "input/encoder.h"
#include "ui/theme.h"
#include "model/aircraft.h"

namespace Web {
static WebServer s_srv(80);
static Ota s_ota = {};
static bool s_setupSubmitted = false;
static uint32_t s_restartAt = 0;
static uint32_t s_lastScanMs = 0;
static OtaDrawFn s_otaDraw = nullptr;
static uint32_t s_otaDrawn = 0;

const Ota& ota() { return s_ota; }
void setOtaDraw(OtaDrawFn fn) { s_otaDraw = fn; }
bool setupSubmitted(bool clear) {
  bool v = s_setupSubmitted;
  if (clear) s_setupSubmitted = false;
  return v;
}

static void sendJson(JsonDocument& doc, int code = 200) {
  String out;
  serializeJson(doc, out);
  s_srv.sendHeader("Cache-Control", "no-store");
  s_srv.send(code, "application/json", out);
}

static void sendOk() { s_srv.send(200, "application/json", "{\"ok\":true}"); }

static void sendErr(const char* msg, int code = 400) {
  JsonDocument d;
  d["error"] = msg;
  sendJson(d, code);
}

static bool body(JsonDocument& doc) {
  if (deserializeJson(doc, s_srv.arg("plain"))) { sendErr("Bad JSON"); return false; }
  return true;
}

static String hex(uint32_t c) {
  char b[8];
  snprintf(b, sizeof b, "#%06lX", (unsigned long)(c & 0xFFFFFF));
  return String(b);
}

// ---------------------------------------------------------------- pages
static void handleRoot() {
  s_srv.sendHeader("Content-Encoding", "gzip");
  s_srv.sendHeader("Cache-Control", "no-cache");
  s_srv.send_P(200, "text/html", (const char*)INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
}

// Phones check these URLs right after joining a network. Anything other than the expected
// answer (here: a redirect) makes them pop up the "Sign in to network" page.
static void redirectToPortal() {
  String url = String("http://") + Net::apIp() + "/";
  s_srv.sendHeader("Location", url, true);
  s_srv.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
  s_srv.send(302, "text/html", "<a href=\"" + url + "\">Set up Flight Radar</a>");
}

static void handleProbe() {
  if (Net::portalActive()) redirectToPortal();
  else s_srv.send(204, "text/plain", "");
}

// captive portal: send every unknown host to the setup page
static void handleCaptive() {
  String host = s_srv.hostHeader();
  bool ours = host == Net::apIp() || host == Net::ip() || host.startsWith(HOSTNAME);
  if (Net::portalActive() && !ours) { redirectToPortal(); return; }
  if (s_srv.uri() == "/" || ours) { handleRoot(); return; }
  s_srv.send(404, "text/plain", "Not found");
}

// ---------------------------------------------------------------- API
static void handleState() {
  JsonDocument d;
  d["portal"] = Net::portalActive();
  d["online"] = Net::online();
  d["ssid"] = Net::ssid();
  d["ip"] = Net::ip();
  d["rssi"] = Net::rssi();
  d["fw"] = FW_VERSION;
  d["setupDone"] = g_set.setupDone;
  d["aircraft"] = AircraftStore::count();
  JsonObject f = d["feed"].to<JsonObject>();
  f["source"] = Feed::sourceName();
  f["ageS"] = Feed::everOk() ? (int)((millis() - Feed::lastOkMs()) / 1000) : -1;
  f["error"] = Feed::lastError();
  JsonObject h = d["home"].to<JsonObject>();
  h["set"] = g_set.hasHome;
  h["lat"] = g_set.homeLat;
  h["lon"] = g_set.homeLon;
  h["name"] = g_set.homeName;
  JsonObject s = d["s"].to<JsonObject>();
  s["facing"] = g_set.facing;
  s["distUnit"] = g_set.distUnit;
  s["altUnit"] = g_set.altUnit;
  s["spdUnit"] = g_set.spdUnit;
  s["groundVis"] = g_set.groundVis;
  s["groundStyle"] = g_set.groundStyle;
  s["altMin"] = g_set.altMin;
  s["altMax"] = g_set.altMax;
  s["catLarge"] = (g_set.catMask >> 0) & 1;
  s["catLight"] = (g_set.catMask >> 1) & 1;
  s["catHeli"] = (g_set.catMask >> 2) & 1;
  s["catOther"] = (g_set.catMask >> 3) & 1;
  s["emergOnly"] = g_set.emergOnly ? 1 : 0;
  s["theme"] = g_set.theme;
  s["autoNight"] = g_set.autoNight ? 1 : 0;
  s["nightTheme"] = g_set.nightTheme;
  s["sweep"] = g_set.sweep;
  s["encReversed"] = g_set.encReversed;
  s["refreshSec"] = g_set.refreshSec;
  s["defaultRange"] = g_set.defaultRange;
  JsonArray th = d["themes"].to<JsonArray>();
  for (int i = 0; i < Themes::count(); i++) {
    const Theme& t = Themes::get(i);
    JsonObject o = th.add<JsonObject>();
    o["name"] = t.name;
    o["bg"] = hex(t.bg);
    o["ring"] = hex(t.ring);
    JsonArray a = o["alt"].to<JsonArray>();
    for (int k = 0; k < 5; k++) a.add(hex(t.alt[k]));
  }
  JsonArray r = d["ranges"].to<JsonArray>();
  for (int i = 0; i < RANGE_COUNT; i++) r.add(Units::dist(RANGES_NM[i]));
  sendJson(d);
}

// ---- Wi-Fi scan: started at boot, kept in a cache, refreshed in the background
struct ScanEntry { String ssid; int8_t rssi; bool open; };
static std::vector<ScanEntry> s_nets;
static bool s_scanning = false;
static uint32_t s_scanDoneMs = 0;

static void startScan() {
  if (s_scanning || Net::state() == Net::State::Connecting) return;  // scanning disturbs a join
  WiFi.scanDelete();
  if (WiFi.scanNetworks(true, false) == WIFI_SCAN_FAILED) return;
  s_scanning = true;
  s_lastScanMs = millis();
}

static void pollScan(uint32_t now) {
  if (s_scanning) {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) {
      if (now - s_lastScanMs > 15000) s_scanning = false;  // give up on a stuck scan
      return;
    }
    s_scanning = false;
    if (n < 0) return;
    s_nets.clear();
    for (int i = 0; i < n && s_nets.size() < 20; i++) {  // results come strongest first
      String ss = WiFi.SSID(i);
      if (!ss.length()) continue;
      bool dup = false;  // one entry per name (mesh networks repeat)
      for (auto& e : s_nets) if (e.ssid == ss) { dup = true; break; }
      if (!dup) s_nets.push_back({ss, (int8_t)WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
    }
    WiFi.scanDelete();
    s_scanDoneMs = now;
    Serial.printf("[web] wifi scan: %u networks\n", (unsigned)s_nets.size());
    return;
  }
  // Keep the list fresh while the setup network is up, but ONLY while no phone is connected:
  // a scan takes the radio off the AP channel for a few seconds, and a phone that probes for
  // a captive portal during that gap decides "no internet" and never shows the sign-in prompt.
  if (Net::portalActive() && Net::portalClients() == 0 && (!s_scanDoneMs || now - s_scanDoneMs > 45000))
    startScan();
}

static void handleScan() {
  // with a phone connected, only scan if we have nothing yet or the user asked (refresh button)
  bool asked = s_srv.hasArg("fresh");
  if (!s_scanning && (s_nets.empty() || asked)) startScan();
  JsonDocument d;
  d["scanning"] = s_scanning;
  JsonArray a = d["networks"].to<JsonArray>();
  for (auto& e : s_nets) {
    JsonObject o = a.add<JsonObject>();
    o["ssid"] = e.ssid;
    o["rssi"] = e.rssi;
    o["open"] = e.open;
  }
  sendJson(d);
}

static void applyUnits(JsonDocument& b) {
  if (b["distUnit"].is<int>()) g_set.distUnit = constrain(b["distUnit"].as<int>(), 0, 2);
  if (b["altUnit"].is<int>()) g_set.altUnit = constrain(b["altUnit"].as<int>(), 0, 1);
  if (b["spdUnit"].is<int>()) g_set.spdUnit = constrain(b["spdUnit"].as<int>(), 0, 2);
}

static void handleSetup() {
  JsonDocument b;
  if (!body(b)) return;
  String ssid = b["ssid"] | "";
  if (!ssid.length()) { sendErr("Missing network name"); return; }
  applyUnits(b);
  JsonObject loc = b["loc"];
  if (!loc.isNull()) {
    String mode = loc["mode"] | "";
    if (mode == "coords") {
      float lat = loc["lat"] | NAN, lon = loc["lon"] | NAN;
      if (isnan(lat) || isnan(lon) || fabsf(lat) > 90 || fabsf(lon) > 180) { sendErr("Bad coordinates"); return; }
      Settings::setHome(lat, lon, "");  // name looked up once online
    } else if (mode == "search") {
      g_set.pendMode = PEND_SEARCH;
      strlcpy(g_set.pendQuery, loc["q"] | "", sizeof g_set.pendQuery);
    } else if (mode == "ip") {
      g_set.pendMode = PEND_IP;
      g_set.pendQuery[0] = 0;
    }
  }
  Settings::saveNow();
  sendOk();
  s_setupSubmitted = true;
  Net::connect(ssid, b["pass"] | "");
}

static void handleWifiStatus() {
  JsonDocument d;
  switch (Net::state()) {
    case Net::State::Connected: d["state"] = "connected"; break;
    case Net::State::Failed: d["state"] = "failed"; break;
    case Net::State::Connecting: d["state"] = "connecting"; break;
    default: d["state"] = Net::online() ? "connected" : "idle"; break;
  }
  d["ip"] = Net::ip();
  d["reason"] = Net::failReason();
  sendJson(d);
}

static void handleWifiChange() {
  JsonDocument b;
  if (!body(b)) return;
  String ssid = b["ssid"] | "";
  if (!ssid.length()) { sendErr("Missing network name"); return; }
  sendOk();
  delay(200);
  s_setupSubmitted = true;
  Net::connect(ssid, b["pass"] | "");
}

static void handleSettings() {
  JsonDocument b;
  if (!body(b)) return;
  applyUnits(b);
  if (b["facing"].is<int>()) g_set.facing = ((b["facing"].as<int>() % 360) + 360) % 360;
  if (b["groundVis"].is<int>()) g_set.groundVis = constrain(b["groundVis"].as<int>(), 0, 3);
  if (b["groundStyle"].is<int>()) g_set.groundStyle = constrain(b["groundStyle"].as<int>(), 0, 2);
  if (b["altMin"].is<int>()) g_set.altMin = constrain(b["altMin"].as<int>(), 0, ALT_MIN_COUNT - 1);
  if (b["altMax"].is<int>()) g_set.altMax = constrain(b["altMax"].as<int>(), 0, ALT_MAX_COUNT - 1);
  const char* cats[] = {"catLarge", "catLight", "catHeli", "catOther"};
  for (int i = 0; i < 4; i++)
    if (b[cats[i]].is<int>()) g_set.catMask = b[cats[i]].as<int>() ? (g_set.catMask | (1 << i)) : (g_set.catMask & ~(1 << i));
  if (b["emergOnly"].is<int>()) g_set.emergOnly = b["emergOnly"].as<int>() != 0;
  if (b["theme"].is<int>()) g_set.theme = constrain(b["theme"].as<int>(), 0, Themes::count() - 1);
  if (b["autoNight"].is<int>()) g_set.autoNight = b["autoNight"].as<int>() != 0;
  if (b["nightTheme"].is<int>()) g_set.nightTheme = constrain(b["nightTheme"].as<int>(), 0, Themes::count() - 1);
  if (b["sweep"].is<int>()) g_set.sweep = constrain(b["sweep"].as<int>(), 0, 2);
  if (b["refreshSec"].is<int>()) g_set.refreshSec = constrain(b["refreshSec"].as<int>(), MIN_REFRESH_S, 60);
  if (b["defaultRange"].is<int>()) g_set.defaultRange = constrain(b["defaultRange"].as<int>(), 0, RANGE_COUNT - 1);
  if (!b["encReversed"].isNull()) {
    g_set.encReversed = b["encReversed"].as<int>() != 0;
    Encoder::setReversed(g_set.encReversed);
  }
  Settings::touch();
  sendOk();
}

static void handleLocation() {
  JsonDocument b;
  if (!body(b)) return;
  float lat = b["lat"] | NAN, lon = b["lon"] | NAN;
  if (b["text"].is<const char*>() && !parseCoords(b["text"], lat, lon)) { sendErr("Coordinates not recognised"); return; }
  if (isnan(lat) || isnan(lon) || fabsf(lat) > 90 || fabsf(lon) > 180) { sendErr("Bad coordinates"); return; }
  Settings::setHome(lat, lon, b["name"] | "");
  sendOk();
}

static void handleGeoSearch() {
  JsonDocument b;
  if (!body(b)) return;
  const char* q = b["q"] | "";
  if (!q[0]) { sendErr("Type an address"); return; }
  if (!Net::online()) { sendErr("The radar is not online"); return; }
  if (!Worker::start(Worker::Job::Search, q)) { sendErr("Busy, try again in a moment", 503); return; }
  sendOk();
}

static void handleGeoIp() {
  if (!Net::online()) { sendErr("The radar is not online"); return; }
  if (!Worker::start(Worker::Job::IpLocate)) { sendErr("Busy, try again in a moment", 503); return; }
  sendOk();
}

static void handleGeo() {
  JsonDocument d;
  switch (Worker::status()) {
    case Worker::Status::Busy: d["status"] = "busy"; break;
    case Worker::Status::Done: d["status"] = "done"; break;
    case Worker::Status::Error: d["status"] = "error"; d["error"] = Worker::error(); break;
    default: d["status"] = "idle"; break;
  }
  JsonArray a = d["places"].to<JsonArray>();
  for (int i = 0; i < Worker::count(); i++) {
    JsonObject o = a.add<JsonObject>();
    o["name"] = Worker::place(i).name;
    o["lat"] = Worker::place(i).lat;
    o["lon"] = Worker::place(i).lon;
  }
  sendJson(d);
}

static void handleResetWifi() { sendOk(); s_restartAt = millis() + 600; s_ota.failed = false; Settings::clearWifi(); }
static void handleResetFactory() { sendOk(); delay(300); Settings::factoryReset(); }

// ---------------------------------------------------------------- OTA
static void handleUpdateDone() {
  bool ok = !Update.hasError() && s_ota.written > 0;
  s_srv.sendHeader("Connection", "close");
  s_srv.send(ok ? 200 : 500, "text/plain", ok ? "OK" : Update.errorString());
  if (ok) s_restartAt = millis() + 800;
  else s_ota.active = false;
}

static void handleUpdateUpload() {
  HTTPUpload& up = s_srv.upload();
  switch (up.status) {
    case UPLOAD_FILE_START:
      s_ota = {true, 0, (uint32_t)s_srv.arg("size").toInt(), false};
      s_otaDrawn = 0;
      if (s_otaDraw) s_otaDraw(0, s_ota.total);
      Serial.printf("[ota] start %s (%lu bytes)\n", up.filename.c_str(), (unsigned long)s_ota.total);
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) { Update.printError(Serial); s_ota.failed = true; }
      break;
    case UPLOAD_FILE_WRITE:
      if (!s_ota.failed && Update.write(up.buf, up.currentSize) != up.currentSize) {
        Update.printError(Serial);
        s_ota.failed = true;
      }
      s_ota.written += up.currentSize;
      feedLoopWDT();  // the whole upload is handled inside one handleClient() call
      if (s_otaDraw && s_ota.written - s_otaDrawn >= 24 * 1024) {
        s_otaDrawn = s_ota.written;
        s_otaDraw(s_ota.written, s_ota.total);
      }
      break;
    case UPLOAD_FILE_END:
      if (!s_ota.failed && Update.end(true)) Serial.printf("[ota] done, %lu bytes\n", (unsigned long)up.totalSize);
      else { Update.printError(Serial); s_ota.failed = true; }
      break;
    case UPLOAD_FILE_ABORTED:
      Update.abort();
      s_ota.failed = true;
      s_ota.active = false;
      Serial.println("[ota] aborted");
      break;
  }
}

void begin() {
  s_srv.on("/", HTTP_GET, handleRoot);
  s_srv.on("/api/state", HTTP_GET, handleState);
  s_srv.on("/api/scan", HTTP_GET, handleScan);
  s_srv.on("/api/setup", HTTP_POST, handleSetup);
  s_srv.on("/api/wifi", HTTP_GET, handleWifiStatus);
  s_srv.on("/api/wifi", HTTP_POST, handleWifiChange);
  s_srv.on("/api/settings", HTTP_POST, handleSettings);
  s_srv.on("/api/location", HTTP_POST, handleLocation);
  s_srv.on("/api/geo/search", HTTP_POST, handleGeoSearch);
  s_srv.on("/api/geo/ip", HTTP_POST, handleGeoIp);
  s_srv.on("/api/geo", HTTP_GET, handleGeo);
  s_srv.on("/api/reset/wifi", HTTP_POST, handleResetWifi);
  s_srv.on("/api/reset/factory", HTTP_POST, handleResetFactory);
  s_srv.on("/api/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  // captive-portal probes (Android, Apple, Windows, Firefox, Samsung, Huawei...)
  for (const char* p : {"/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
                        "/success.txt", "/ncsi.txt", "/connecttest.txt", "/redirect", "/canonical.html",
                        "/mobile/status.php", "/kindle-wifi/wifistub.html", "/chat"})
    s_srv.on(p, handleProbe);
  s_srv.onNotFound(handleCaptive);
  s_srv.begin();
  startScan();  // have a list ready before the phone even connects
  Serial.printf("[web] server up, page %u bytes gzip\n", (unsigned)INDEX_HTML_GZ_LEN);
}

void loop() {
  s_srv.handleClient();
  pollScan(millis());
  if (s_restartAt && (int32_t)(millis() - s_restartAt) >= 0) {
    Serial.println("[web] restarting");
    delay(100);
    ESP.restart();
  }
}
}  // namespace Web
