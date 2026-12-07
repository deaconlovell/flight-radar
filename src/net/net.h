#pragma once
#include <Arduino.h>

namespace Net {
enum class State : uint8_t {
  Portal,      // no saved network: setup portal only
  Connecting,  // trying a network (portal may also be up)
  Connected,
  Failed,      // a network entered in the portal could not be joined (portal stays up)
  Lost,        // saved network unreachable for a while: portal reopened, still retrying
};

void begin();
void loop(uint32_t now);

State state();
uint32_t stateSince();
bool online();
bool portalActive();
int portalClients();
bool userAttempt();             // current/last attempt came from the setup page

void connect(const String& ssid, const String& pass);  // save + try (from setup page)
void resetWifi();               // forget network and restart into setup
const char* failReason();
String ssid();
String ip();
String apIp();
int rssi();
bool timeValid();
}  // namespace Net
