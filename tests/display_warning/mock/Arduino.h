// The one of the popup test, with a delay() that the test can measure.
#pragma once
#define delay popupDelay
#include "../../popup/mock/Arduino.h"
#undef delay
void delay(unsigned long ms);
