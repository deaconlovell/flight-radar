#pragma once
#include <Arduino.h>

namespace SysInfo {
struct Info {
  uint32_t flashReal;    // from JEDEC id
  uint32_t flashConfig;  // from image header
  bool psram;
  uint32_t psramSize;
  uint32_t sketchSize;
  uint32_t otaSlotSize;
  uint32_t fsPartSize;
};

const Info& collect();   // gathered once at boot
void printBoot();        // full boot report over serial
void printStatus();      // periodic heap / PSRAM line
String uptime();

void ledSet(uint8_t r, uint8_t g, uint8_t b);
void ledBootTest();      // R, G, B blink so the LED pin can be verified
}  // namespace SysInfo
