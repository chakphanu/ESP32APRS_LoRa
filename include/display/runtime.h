#pragma once

#include <stdint.h>

class String;

extern int timeHalfSec;
extern unsigned long timeSec;
extern bool gps_mode;
extern long oledSleepTimeout;
extern bool showDisp;
extern uint8_t curTab;

void msgBox(String msg);
// An explicit button or encoder request interrupts the current popup.
void requestDisplayPage();

#if defined OLED || defined ST7735_160x80
void serviceDisplay();
#endif

void initBootDisplay(int BootReason);
void finishBootDisplay();

#ifdef OLED
void showFactoryResetMessage();
// Task context, serialized with display rendering. Call after known rail loss.
void invalidateOledPower();
// Try one restore on the boot-approved panel binding; caller schedules retries.
bool restoreOled();
#endif
