#include "sysinfo.h"
#include "config.h"
#include "esp_flash.h"
#include "esp_partition.h"
#include "display/display.h"

namespace SysInfo {
static Info s_info;
static bool s_collected = false;

const Info& collect() {
  if (s_collected) return s_info;
  uint32_t id = 0;
  if (esp_flash_read_id(nullptr, &id) == ESP_OK && (id & 0xFF) >= 16 && (id & 0xFF) <= 28)
    s_info.flashReal = 1UL << (id & 0xFF);
  s_info.flashConfig = ESP.getFlashChipSize();
  s_info.psram = psramFound();
  s_info.psramSize = ESP.getPsramSize();
  s_info.sketchSize = ESP.getSketchSize();
  s_info.otaSlotSize = ESP.getFreeSketchSpace();  // size of the other OTA slot
  const esp_partition_t* p =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  s_info.fsPartSize = p ? p->size : 0;
  s_collected = true;
  return s_info;
}

void printBoot() {
  const Info& i = collect();
  Serial.println();
  Serial.println(F("========== FLIGHT RADAR " FW_VERSION " =========="));
  Serial.printf("Chip: %s rev %d, %d cores @ %lu MHz\n", ESP.getChipModel(), ESP.getChipRevision(),
                ESP.getChipCores(), (unsigned long)ESP.getCpuFreqMHz());
  Serial.printf("Flash: %lu KB real (JEDEC), %lu KB configured  %s\n", i.flashReal / 1024,
                i.flashConfig / 1024, i.flashReal == 4UL * 1024 * 1024 ? "[OK 4MB]" : "[CHECK]");
  Serial.printf("PSRAM: %s, %lu KB  %s\n", i.psram ? "found" : "NOT FOUND", i.psramSize / 1024,
                (i.psram && i.psramSize >= 2000000) ? "[OK 2MB]" : "[CHECK]");
  Serial.printf("Firmware: %lu KB used of %lu KB OTA slot (%.1f%%), %lu KB free\n",
                i.sketchSize / 1024, i.otaSlotSize / 1024, 100.0 * i.sketchSize / i.otaSlotSize,
                (i.otaSlotSize - i.sketchSize) / 1024);
  Serial.printf("LittleFS partition: %lu KB\n", i.fsPartSize / 1024);
  printStatus();
}

void printStatus() {
  Serial.printf("[sys] up %s  heap free %lu KB (min %lu)  PSRAM free %lu KB  fps %.1f (frame %.1f ms, push %.1f ms)\n",
                uptime().c_str(), (unsigned long)ESP.getFreeHeap() / 1024,
                (unsigned long)ESP.getMinFreeHeap() / 1024, (unsigned long)ESP.getFreePsram() / 1024,
                Display::fps(), Display::frameMs(), Display::pushMs());
}

String uptime() {
  uint32_t s = millis() / 1000;
  char buf[24];
  snprintf(buf, sizeof buf, "%lud %02lu:%02lu:%02lu", s / 86400, (s / 3600) % 24, (s / 60) % 60, s % 60);
  return String(buf);
}

void ledSet(uint8_t r, uint8_t g, uint8_t b) { neopixelWrite(LED_RGB_PIN, r, g, b); }

void ledBootTest() {
  const uint8_t v = LED_BRIGHTNESS;
  ledSet(v, 0, 0); delay(250);
  ledSet(0, v, 0); delay(250);
  ledSet(0, 0, v); delay(250);
  ledSet(0, 0, 0);
}
}  // namespace SysInfo
