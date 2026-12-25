#pragma once

void initEarlyHardware();
// After the settings are loaded: the PMU of a board where a radio can have its reset pin.
// All others have theirs set up by initEarlyHardware().
void initPowerAfterSettings();

void initBoardPins();
