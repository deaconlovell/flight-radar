#pragma once
#include <Arduino.h>
#include <functional>

// First-time setup, Wi-Fi status and dialogs: decides which screen shows when.
namespace Flow {
void begin();                // choose the first screen after boot
void loop(uint32_t now);

void next();                 // advance the setup wizard
bool inWizard();
bool themeStep();            // Themes screen is part of the wizard right now
void runFacing(bool fromSettings);
void facingDone();
void showWebAddress();
void confirm(const char* title, const char* text, const char* okLabel, std::function<void()> fn);
}  // namespace Flow
