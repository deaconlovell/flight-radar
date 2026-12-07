#pragma once
#include <Arduino.h>

// Moving fake aircraft that feed the store exactly like a real poll would (stage 2 demo).
namespace Sim {
void begin(float homeLat, float homeLon);
void loop(uint32_t now);
void setHome(float homeLat, float homeLon);  // re-centre the fake traffic
}  // namespace Sim
