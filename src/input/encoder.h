#pragma once
#include <Arduino.h>

namespace Encoder {
enum class Button : uint8_t { None, Short, Long, Hold10s };

void begin();
void poll();                 // call every loop: button debounce + burst measurement

int takeSteps();             // net detent steps since last call (+ = clockwise after reversal)
Button takeButton();         // next queued button event
bool isPressed();
uint32_t heldMs();           // how long the button has been held (0 if released)

void setReversed(bool r);
bool reversed();
void setStepsPerDetent(uint8_t spd);  // 1, 2 or 4
uint8_t stepsPerDetent();

// diagnostics for bring-up
int32_t rawCount();          // raw quadrature transitions
int32_t lastBurstRaw();      // raw transitions in the last turn (turn exactly one click to read per-detent)
int32_t lastBurstSteps();    // detent steps emitted during that turn
}  // namespace Encoder
