#pragma once

#include <stdint.h>

class String;

extern bool gps_mode;
extern uint8_t curTab;

void msgBox(String msg);
// Show the page curTab, for the full time and also over a popup. loopTask only.
void selectDisplayPage();
// The same for a short press. True if it means the next page, because one was in view.
bool pressDisplayButton();
// loopTask only, before it cuts the power or sleeps, also while it holds the I2C bus paused.
// The panel gets black and is switched off. In CommandMode::Insecure it stays on for the mark,
// unless this is for good.
void darkenDisplay(bool forGood = false);

// These exist only with a display.
void startDisplay();
void serviceDisplay();
// The panel had no power. What it should show is drawn again.
void displayContentLost();
// The panel has no power from now on, until the device does not save power any more. Not of an OLED.
void invalidateTftPower();

void initBootDisplay(int BootReason);
void finishBootDisplay();

// These exist only with an OLED.
void showFactoryResetMessage();
// Task context, serialized with display rendering. Call after known rail loss.
void invalidateOledPower();
// Try one restore on the boot-approved panel binding; caller schedules retries.
bool restoreOled();
