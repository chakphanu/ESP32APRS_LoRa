#pragma once

void initEarlyHardware();

// Does nothing on a board without a clock chip.
void restoreRtcClock();

void initBoardPins();

extern unsigned long timeLEDoff, timeLEDon;
