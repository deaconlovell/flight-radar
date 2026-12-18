#pragma once
#include "display/display.h"
#include "model/aircraft.h"

// Side-view aircraft silhouettes drawn from vector shapes (no image files), one per family.
namespace Silhouette {
enum Family : uint8_t { NARROW, WIDE, JUMBO, REGIONAL, BIZJET, TURBOPROP, HIGHWING, LOWWING, HELI, FIGHTER, HEAVYLIFT };
Family familyOf(const AcReport& r);
const char* familyName(Family f);
// Drawn nose-right, centred on (cx, cy), about `w` px long.
void draw(LGFX_Sprite& s, Family f, int cx, int cy, int w, uint16_t body, uint16_t detail);
}  // namespace Silhouette
