#pragma once

void initEarlyHardware();

#ifdef PCF85063
void restoreRtcClock();
#else
inline void restoreRtcClock() {}
#endif

void initBoardPins();

extern unsigned long timeLEDoff, timeLEDon;
