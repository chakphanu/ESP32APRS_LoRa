#pragma once

#include <Arduino.h>

// Formats TX power (radio setting + external PA gain, capped at the PA limit).
String txPowerText(int powerDbm, int paDbm, int maxDbm = 1000);
String txPowerString(int powerDbm, int paDbm, int maxDbm = 1000);
