#include "encoder.h"
#include "config.h"
#include "soc/gpio_reg.h"

namespace Encoder {

// index = (prev << 2) | cur, state = (A << 1) | B
static const int8_t QDEC[16] = {0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0};

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile int32_t s_raw = 0;
static volatile int32_t s_acc = 0;
static volatile int32_t s_steps = 0;     // pending detent steps (unreversed)
static volatile int32_t s_stepsTotal = 0;
static volatile uint8_t s_prev = 3;
static volatile int8_t s_lastDir = 1;
static volatile uint32_t s_lastEdgeMs = 0;
static volatile uint8_t s_spd = ENC_STEPS_PER_DETENT;
static bool s_reversed = ENC_REVERSED;

static inline uint8_t IRAM_ATTR readAB() {
  uint32_t in = REG_READ(GPIO_IN_REG);
  return (((in >> ENC_PIN_A) & 1) << 1) | ((in >> ENC_PIN_B) & 1);
}

static void IRAM_ATTR encIsr() {
  portENTER_CRITICAL_ISR(&s_mux);
  uint8_t s = readAB();
  int8_t d = QDEC[(s_prev << 2) | s];
  // both bits changed = an edge was missed; assume it continued in the last direction
  if (!d && (s_prev ^ s) == 3) d = 2 * s_lastDir;
  else if (d) s_lastDir = d;
  s_prev = s;
  if (d) {
    s_raw += d;
    s_acc += d;
    s_lastEdgeMs = millis();
    // Emit a step only when the encoder is back in a resting (detent) state.
    uint8_t spd = s_spd;
    bool rest = (spd >= 4) ? (s == 3) : (spd == 2) ? (s == 3 || s == 0) : true;
    if (rest) {
      int32_t thr = spd >= 4 ? 2 : 1;
      if (s_acc >= thr) { s_steps++; s_stepsTotal++; }
      else if (s_acc <= -thr) { s_steps--; s_stepsTotal--; }
      s_acc = 0;
    }
  }
  portEXIT_CRITICAL_ISR(&s_mux);
}

// ---- button ----
static Button s_queue[4];
static uint8_t s_qHead = 0, s_qLen = 0;
static bool s_stable = false, s_lastRead = false;
static uint32_t s_changeMs = 0, s_downMs = 0;
static bool s_longFired = false, s_holdFired = false;

static void push(Button b) {
  if (s_qLen < 4) { s_queue[(s_qHead + s_qLen) % 4] = b; s_qLen++; }
}

// ---- burst measurement ----
static int32_t s_burstStartRaw = 0, s_burstStartSteps = 0;
static int32_t s_lastBurstRaw = 0, s_lastBurstSteps = 0;

void begin() {
  pinMode(ENC_PIN_A, INPUT_PULLUP);
  pinMode(ENC_PIN_B, INPUT_PULLUP);
  pinMode(ENC_PIN_SW, INPUT_PULLUP);
  delay(2);
  s_prev = readAB();
  attachInterrupt(digitalPinToInterrupt(ENC_PIN_A), encIsr, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENC_PIN_B), encIsr, CHANGE);
}

void poll() {
  uint32_t now = millis();

  // button debounce
  bool r = digitalRead(ENC_PIN_SW) == LOW;
  if (r != s_lastRead) { s_lastRead = r; s_changeMs = now; }
  if (r != s_stable && now - s_changeMs >= BTN_DEBOUNCE_MS) {
    s_stable = r;
    if (r) {
      s_downMs = now; s_longFired = false; s_holdFired = false;
    } else if (!s_longFired) {
      push(Button::Short);
    }
  }
  if (s_stable) {
    uint32_t held = now - s_downMs;
    if (!s_longFired && held >= BTN_LONG_MS) { s_longFired = true; push(Button::Long); }
    if (!s_holdFired && held >= BTN_RESET_MS) { s_holdFired = true; push(Button::Hold10s); }
  }

  // a "burst" ends after 300 ms without edges
  portENTER_CRITICAL(&s_mux);
  int32_t raw = s_raw, total = s_stepsTotal;
  uint32_t last = s_lastEdgeMs;
  portEXIT_CRITICAL(&s_mux);
  if (raw != s_burstStartRaw && now - last > 300) {
    s_lastBurstRaw = raw - s_burstStartRaw;
    s_lastBurstSteps = total - s_burstStartSteps;
    s_burstStartRaw = raw;
    s_burstStartSteps = total;
    Serial.printf("[enc] turn ended: %ld raw transitions -> %ld steps (spd=%u)\n",
                  (long)s_lastBurstRaw, (long)s_lastBurstSteps, s_spd);
  }
}

int takeSteps() {
  portENTER_CRITICAL(&s_mux);
  int32_t s = s_steps;
  s_steps = 0;
  portEXIT_CRITICAL(&s_mux);
  return s_reversed ? -s : s;
}

Button takeButton() {
  if (!s_qLen) return Button::None;
  Button b = s_queue[s_qHead];
  s_qHead = (s_qHead + 1) % 4;
  s_qLen--;
  return b;
}

bool isPressed() { return s_stable; }
uint32_t heldMs() { return s_stable ? millis() - s_downMs : 0; }
void setReversed(bool r) { s_reversed = r; }
bool reversed() { return s_reversed; }

void setStepsPerDetent(uint8_t spd) {
  if (spd != 1 && spd != 2 && spd != 4) spd = 4;
  portENTER_CRITICAL(&s_mux);
  s_spd = spd;
  s_acc = 0;
  portEXIT_CRITICAL(&s_mux);
}
uint8_t stepsPerDetent() { return s_spd; }

int32_t rawCount() { return s_raw; }
int32_t lastBurstRaw() { return s_lastBurstRaw; }
int32_t lastBurstSteps() { return s_lastBurstSteps; }
}  // namespace Encoder
