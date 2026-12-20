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

#if defined OLED || defined ST7735_160x80
void serviceDisplay();
#endif

void initBootDisplay(int BootReason);
void finishBootDisplay();

#ifdef OLED
void showFactoryResetMessage();
#endif
