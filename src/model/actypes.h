#pragma once
#include <Arduino.h>
#include "aircraft.h"

// Friendly aircraft names: API description (title-cased) -> built-in ICAO type table -> type code -> callsign.
namespace AcTypes {
const char* lookup(const char* icaoType);                 // nullptr if not in the table
void friendlyName(const AcReport& r, char* out, size_t n);
const char* categoryName(const char* cat);                // "Large", "Helicopter", ...
}  // namespace AcTypes
