#include "net.h"
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <time.h>
#include "config.h"
#include "settings/settings.h"

namespace Net {
static State s_state = State::Portal;
static uint32_t s_since = 0;
static DNSServer s_dns;
static bool s_portal = false;
static uint32_t s_portalStopAt = 0;
static bool s_wasConnected = false;
static bool s_userAttempt = false;
static uint32_t s_attemptMs = 0, s_lastRetryMs = 0, s_offlineSince = 0;
static volatile uint8_t s_lastReason = 0;
static String s_ssid, s_pass;

static void setState(State st) {
  if (st == s_state) return;
  s_state = st;
  s_since = millis();
  static const char* names[] = {"PORTAL", "CONNECTING", "CONNECTED", "FAILED", "LOST"};
  Serial.printf("[net] state -> %s\n", names[(int)st]);
}

static void onDisconnect(WiFiEvent_t, WiFiEventInfo_t info) {
  s_lastReason = info.wifi_sta_disconnected.reason;
}

static void startPortal() {
  if (s_portal) return;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(IPAddress(AP_IP_BYTES), IPAddress(AP_IP_BYTES), IPAddress(255, 255, 255, 0));
  WiFi.softAP(AP_SSID);
  s_dns.setErrorReplyCode(DNSReplyCode::NoError);
  s_dns.setTTL(1);  // phones must not cache the fake answers after setup
  s_dns.start(53, "*", WiFi.softAPIP());
  s_portal = true;
  s_portalStopAt = 0;
  Serial.printf("[net] setup portal \"%s\" at %s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
}

static void stopPortal() {
  if (!s_portal) return;
  s_dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  s_portal = false;
  Serial.println("[net] setup portal closed");
}

static void beginSta() {
  s_lastReason = 0;
  WiFi.disconnect(false, false);
  WiFi.begin(s_ssid.c_str(), s_pass.c_str());
  s_lastRetryMs = millis();
}

void begin() {
  WiFi.persistent(false);       // credentials live in our own NVS namespace
  WiFi.setAutoReconnect(false); // reconnects are managed here
  WiFi.setHostname(HOSTNAME);
  WiFi.mode(WIFI_STA);
  WiFi.onEvent(onDisconnect, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  s_offlineSince = millis();
  if (Settings::hasWifi()) {
    s_ssid = Settings::wifiSsid();
    s_pass = Settings::wifiPass();
    s_attemptMs = millis();
    beginSta();
    setState(State::Connecting);
  } else {
    startPortal();
    s_state = State::Portal;
    s_since = millis();
  }
}

void connect(const String& ssid, const String& pass) {
  s_ssid = ssid;
  s_pass = pass;
  Settings::setWifi(ssid, pass);
  s_userAttempt = true;
  s_attemptMs = millis();
  if (!s_portal) WiFi.mode(WIFI_STA);
  beginSta();
  setState(State::Connecting);
  Serial.printf("[net] joining \"%s\"\n", ssid.c_str());
}

static void onConnected(uint32_t now) {
  setState(State::Connected);
  Serial.printf("[net] connected to \"%s\", IP %s, RSSI %d\n", s_ssid.c_str(),
                WiFi.localIP().toString().c_str(), WiFi.RSSI());
  MDNS.end();
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
  configTime(0, 0, NTP_SERVER);
  if (s_portal) {
    // if the home network uses the same subnet as the setup network, internet traffic would be
    // routed to ourselves: close the portal at once
    IPAddress a = WiFi.localIP(), b = WiFi.softAPIP();
    bool clash = a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
    if (clash) Serial.println("[net] home subnet clashes with setup network, closing portal");
    s_portalStopAt = clash ? now : now + (s_userAttempt ? PORTAL_LINGER_MS : 15000);
    if (clash) stopPortal();
  }
}

void loop(uint32_t now) {
  if (s_portal)
    for (int i = 0; i < 4; i++) s_dns.processNextRequest();  // phones send bursts of lookups

  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !s_wasConnected) onConnected(now);
  if (!up && s_wasConnected) {
    Serial.printf("[net] connection lost (reason %u)\n", s_lastReason);
    s_offlineSince = now;
    s_attemptMs = now;
    s_userAttempt = false;
    beginSta();
    setState(State::Connecting);
  }
  s_wasConnected = up;

  if (up) {
    s_offlineSince = now;
    if (s_portal && s_portalStopAt && (int32_t)(now - s_portalStopAt) >= 0) {
      // wait for the phone to leave, but never more than 10 extra minutes
      if (portalClients() == 0 || now - s_portalStopAt > 600000) stopPortal();
    }
    return;
  }

  switch (s_state) {
    case State::Connecting:
      if (s_userAttempt && now - s_attemptMs > WIFI_CONNECT_TIMEOUT_MS) {
        WiFi.disconnect(false, false);  // stop hopping channels so the phone stays on the portal
        startPortal();                  // (e.g. Wi-Fi changed from the home page and it failed)
        setState(State::Failed);
      } else if (!s_userAttempt) {
        if (now - s_lastRetryMs > 15000) beginSta();
        if (now - s_attemptMs > WIFI_LOST_PORTAL_MS) {
          startPortal();
          setState(State::Lost);
        }
      }
      break;
    case State::Lost:
      if (now - s_lastRetryMs > WIFI_RETRY_MS && portalClients() == 0) beginSta();
      break;
    default:
      break;
  }

  // self-restart after a long time offline with a saved network (and nobody on the portal)
  if (Settings::hasWifi() && now - s_offlineSince > WIFI_RESTART_AFTER_MS && portalClients() == 0) {
    Serial.println("[net] offline too long, restarting");
    delay(100);
    ESP.restart();
  }
}

State state() { return s_state; }
uint32_t stateSince() { return s_since; }
bool online() { return WiFi.status() == WL_CONNECTED; }
bool portalActive() { return s_portal; }
int portalClients() { return s_portal ? WiFi.softAPgetStationNum() : 0; }
bool userAttempt() { return s_userAttempt; }

void resetWifi() {
  Settings::clearWifi();
  WiFi.disconnect(true, true);
  delay(300);
  ESP.restart();
}

const char* failReason() {
  switch (s_lastReason) {
    case 0: return "No answer from the network";
    case 201: return "Network not found. It must be 2.4 GHz and in range";
    case 2: case 15: case 202: case 204: return "Wrong password?";
    default: return "Could not connect";
  }
}

String ssid() { return s_ssid; }
String ip() { return online() ? WiFi.localIP().toString() : String(); }
String apIp() { return WiFi.softAPIP().toString(); }
int rssi() { return online() ? WiFi.RSSI() : 0; }
bool timeValid() { return time(nullptr) > 1700000000; }
}  // namespace Net
