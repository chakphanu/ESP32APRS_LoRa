#pragma once

void initEarlyHardware();

#ifdef PCF85063
void restoreRtcClock();
#endif

void initBoardPins();

extern unsigned long timeLEDoff, timeLEDon;
