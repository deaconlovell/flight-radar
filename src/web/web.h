#pragma once
#include <Arduino.h>

namespace Web {
void begin();
void loop();

struct Ota { bool active; uint32_t written, total; bool failed; };
const Ota& ota();
bool setupSubmitted(bool clear = true);  // the portal form was just saved
// The upload blocks the main loop, so the UI registers a direct progress painter.
typedef void (*OtaDrawFn)(uint32_t written, uint32_t total);
void setOtaDraw(OtaDrawFn fn);
}  // namespace Web
