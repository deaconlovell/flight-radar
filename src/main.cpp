// Flight Radar — Stage 1: hardware bring-up
// Pages (short press cycles): DISPLAY test, ENCODER test, SYSTEM info.
// Serial commands: r = reverse encoder, 1/2/4 = steps per detent, i = boot info, l = LED test.

#include <Arduino.h>
#include "config.h"
#include "display/display.h"
#include "input/encoder.h"
#include "sys/sysinfo.h"

using Display::fb;

enum Page : uint8_t { PAGE_DISPLAY, PAGE_ENCODER, PAGE_SYSTEM, PAGE_COUNT };
static uint8_t g_page = PAGE_DISPLAY;
static int32_t g_count = 0;
static const char* g_lastEvent = "";
static uint32_t g_lastEventMs = 0;
static uint32_t g_ledOffMs = 0;

static constexpr int CX = SCREEN_CX, CY = SCREEN_CY;

static void triangle(float x, float y, float headingDeg, float size, uint16_t col) {
  float a = (headingDeg - 90) * DEG_TO_RAD;  // 0 deg = up
  float ca = cosf(a), sa = sinf(a);
  auto P = [&](float px, float py, float& ox, float& oy) {
    ox = x + px * ca - py * sa;
    oy = y + px * sa + py * ca;
  };
  float x0, y0, x1, y1, x2, y2;
  P(size, 0, x0, y0);
  P(-size * 0.7f, size * 0.6f, x1, y1);
  P(-size * 0.7f, -size * 0.6f, x2, y2);
  fb.fillTriangle(x0, y0, x1, y1, x2, y2, col);
}

static void drawSafeCircle() {
  // dashed outline of the 190 px safe circle
  for (int d = 0; d < 360; d += 6) {
    float a = d * DEG_TO_RAD;
    fb.drawPixel(CX + SAFE_RADIUS * cosf(a), CY + SAFE_RADIUS * sinf(a), TFT_ORANGE);
    fb.drawPixel(CX + SAFE_RADIUS * cosf(a + 0.02f), CY + SAFE_RADIUS * sinf(a + 0.02f), TFT_ORANGE);
  }
}

static void pageDisplay(uint32_t now) {
  fb.fillScreen(fb.color565(4, 8, 20));
  fb.drawCircle(CX, CY, 119, fb.color565(60, 60, 60));   // physical edge
  uint16_t ring = fb.color565(0, 110, 70);
  for (int r = 30; r <= 90; r += 30) fb.drawCircle(CX, CY, r, ring);
  fb.drawFastHLine(CX - 90, CY, 180, fb.color565(0, 50, 35));
  fb.drawFastVLine(CX, CY - 90, 180, fb.color565(0, 50, 35));
  drawSafeCircle();

  // north marker on the rim
  fb.setTextDatum(middle_center);
  fb.setTextColor(TFT_WHITE);
  fb.drawString("N", CX, CY - 104, &fonts::Font2);

  // rotating triangles
  float t = now / 1000.0f;
  triangle(CX, CY, fmodf(t * 60, 360), 9, TFT_YELLOW);
  float orbit = t * 40 + g_count * 15;
  float ox = CX + 75 * sinf(orbit * DEG_TO_RAD), oy = CY - 75 * cosf(orbit * DEG_TO_RAD);
  triangle(ox, oy, orbit + 90, 7, TFT_CYAN);

  // text
  fb.setTextColor(TFT_WHITE);
  fb.drawString("FLIGHT RADAR", CX, CY - 62, &fonts::FreeSansBold9pt7b);
  fb.setTextColor(fb.color565(160, 160, 160));
  fb.drawString("stage 1 bring-up", CX, CY - 44, &fonts::Font2);

  // colour swatches (verify RGB order and inversion)
  static const struct { uint16_t c; const char* l; } sw[] = {
      {TFT_RED, "R"}, {TFT_GREEN, "G"}, {TFT_BLUE, "B"}, {TFT_WHITE, "W"},
      {TFT_CYAN, "C"}, {TFT_MAGENTA, "M"}, {TFT_YELLOW, "Y"}};
  const int n = 7, w = 18, gap = 3, x0 = CX - (n * w + (n - 1) * gap) / 2, y0 = CY + 28;
  for (int i = 0; i < n; i++) {
    int x = x0 + i * (w + gap);
    fb.fillRect(x, y0, w, 16, sw[i].c);
    fb.setTextColor(i == 2 ? TFT_WHITE : TFT_BLACK);
    fb.drawString(sw[i].l, x + w / 2, y0 + 8, &fonts::Font2);
  }
  // altitude-band style gradient
  for (int i = 0; i < 147; i++) {
    float h = i / 147.0f;
    uint8_t r = h < 0.5f ? 255 : 255 * (1 - (h - 0.5f) * 2);
    uint8_t g = h < 0.5f ? 255 * h * 2 : 255;
    uint8_t b = h > 0.75f ? 255 * (h - 0.75f) * 4 : 0;
    fb.drawFastVLine(x0 + i, y0 + 20, 6, fb.color565(r, g, b));
  }

  fb.setTextColor(fb.color565(160, 160, 160));
  char buf[40];
  snprintf(buf, sizeof buf, "%.0f fps   knob %ld", Display::fps(), (long)g_count);
  fb.drawString(buf, CX, CY + 66, &fonts::Font2);
}

static void pageEncoder(uint32_t now) {
  fb.fillScreen(TFT_BLACK);
  drawSafeCircle();
  // dial: pointer moves one notch (18 deg) per click
  for (int i = 0; i < 20; i++) {
    float a = i * 18 * DEG_TO_RAD;
    fb.fillCircle(CX + 85 * sinf(a), CY - 85 * cosf(a), 2, fb.color565(70, 70, 70));
  }
  float pa = (g_count % 20) * 18 * DEG_TO_RAD;
  fb.fillCircle(CX + 85 * sinf(pa), CY - 85 * cosf(pa), 5, TFT_CYAN);

  fb.setTextDatum(middle_center);
  fb.setTextColor(TFT_WHITE);
  fb.drawString("ENCODER", CX, CY - 60, &fonts::FreeSansBold9pt7b);

  char buf[48];
  snprintf(buf, sizeof buf, "%ld", (long)g_count);
  fb.setTextColor(TFT_CYAN);
  fb.drawString(buf, CX, CY - 15, &fonts::Font7);

  fb.setTextColor(fb.color565(180, 180, 180));
  snprintf(buf, sizeof buf, "raw %ld   last turn %ld", (long)Encoder::rawCount(),
           (long)Encoder::lastBurstRaw());
  fb.drawString(buf, CX, CY + 24, &fonts::Font2);
  snprintf(buf, sizeof buf, "per click %u  rev %s", Encoder::stepsPerDetent(),
           Encoder::reversed() ? "ON" : "off");
  fb.drawString(buf, CX, CY + 40, &fonts::Font2);

  // button state + last event
  fb.fillCircle(CX, CY + 62, 7, Encoder::isPressed() ? TFT_GREEN : fb.color565(40, 40, 40));
  if (now - g_lastEventMs < 1500) {
    fb.setTextColor(TFT_YELLOW);
    fb.drawString(g_lastEvent, CX, CY + 80, &fonts::Font2);
  }
}

static void pageSystem() {
  const auto& i = SysInfo::collect();
  fb.fillScreen(fb.color565(8, 8, 8));
  drawSafeCircle();
  fb.setTextDatum(middle_center);
  fb.setTextColor(TFT_WHITE);
  fb.drawString("SYSTEM", CX, CY - 72, &fonts::FreeSansBold9pt7b);

  char lines[8][34];
  snprintf(lines[0], 34, "%s rev%d %luMHz", ESP.getChipModel(), ESP.getChipRevision(),
           (unsigned long)ESP.getCpuFreqMHz());
  snprintf(lines[1], 34, "Flash %luK  PSRAM %luK", i.flashReal / 1024, i.psramSize / 1024);
  snprintf(lines[2], 34, "Heap free %luK", (unsigned long)ESP.getFreeHeap() / 1024);
  snprintf(lines[3], 34, "PSRAM free %luK", (unsigned long)ESP.getFreePsram() / 1024);
  snprintf(lines[4], 34, "FW %luK / %luK", i.sketchSize / 1024, i.otaSlotSize / 1024);
  snprintf(lines[5], 34, "LittleFS %luK", i.fsPartSize / 1024);
  snprintf(lines[6], 34, "Up %s", SysInfo::uptime().c_str());
  snprintf(lines[7], 34, "v" FW_VERSION);
  fb.setTextColor(fb.color565(190, 190, 190));
  for (int k = 0; k < 8; k++) fb.drawString(lines[k], CX, CY - 48 + k * 16, &fonts::Font2);
}

static void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 'r': Encoder::setReversed(!Encoder::reversed());
        Serial.printf("[enc] reversed = %d\n", Encoder::reversed()); break;
      case '1': case '2': case '4': Encoder::setStepsPerDetent(c - '0');
        Serial.printf("[enc] steps per detent = %u\n", Encoder::stepsPerDetent()); break;
      case 'i': SysInfo::printBoot(); break;
      case 'l': SysInfo::ledBootTest(); break;
      default: break;
    }
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) delay(10);

  SysInfo::ledBootTest();
  Encoder::begin();
  bool fbOk = Display::begin();
  SysInfo::printBoot();
  if (!fbOk) Serial.println("!! frame buffer allocation in PSRAM failed");
  Serial.println("Serial cmds: r=reverse, 1/2/4=steps per click, i=info, l=LED test");
  enableLoopWDT();
}

void loop() {
  uint32_t now = millis();
  Encoder::poll();
  handleSerial();

  int steps = Encoder::takeSteps();
  if (steps) {
    g_count += steps;
    Serial.printf("[enc] %+d -> count %ld\n", steps, (long)g_count);
  }

  switch (Encoder::takeButton()) {
    case Encoder::Button::Short:
      g_page = (g_page + 1) % PAGE_COUNT;
      g_lastEvent = "SHORT press"; g_lastEventMs = now;
      SysInfo::ledSet(0, 0, LED_BRIGHTNESS); g_ledOffMs = now + 120;
      Serial.printf("[btn] short -> page %u\n", g_page);
      break;
    case Encoder::Button::Long:
      g_lastEvent = "LONG press"; g_lastEventMs = now;
      SysInfo::ledSet(0, LED_BRIGHTNESS, 0); g_ledOffMs = now + 300;
      Serial.println("[btn] long (700 ms)");
      break;
    case Encoder::Button::Hold10s:
      g_lastEvent = "HOLD 10 s (reset)"; g_lastEventMs = now;
      SysInfo::ledSet(LED_BRIGHTNESS, 0, 0); g_ledOffMs = now + 1000;
      Serial.println("[btn] 10 s hold (factory-reset gesture — no action in stage 1)");
      break;
    default: break;
  }
  if (g_ledOffMs && (int32_t)(now - g_ledOffMs) >= 0) { SysInfo::ledSet(0, 0, 0); g_ledOffMs = 0; }

  switch (g_page) {
    case PAGE_DISPLAY: pageDisplay(now); break;
    case PAGE_ENCODER: pageEncoder(now); break;
    default: pageSystem(); break;
  }
  Display::present();

  static uint32_t lastStatus = 0;
  if (now - lastStatus >= STATUS_PRINT_MS) { lastStatus = now; SysInfo::printStatus(); }
}
