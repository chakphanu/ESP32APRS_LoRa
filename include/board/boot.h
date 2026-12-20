#pragma once

void initEarlyHardware();

#ifdef PCF85063
void restoreRtcClock();
#endif

#if defined(BUOY) || defined(BV5DJ_BOARD)
void initBoardPins();
#endif

extern unsigned long timeLEDoff, timeLEDon;
