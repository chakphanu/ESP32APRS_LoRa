#pragma once

#include "Arduino.h"

#define DST_MN 0

// Time-setting commands are outside this regression. Fail before any host I/O.
using MockTimezone = struct timezone;
inline int mockSetTimeOfDay(const timeval *, const MockTimezone *) { std::abort(); }

#define timezone MockTimezone
#define settimeofday mockSetTimeOfDay

inline void systemRestart(const char *) { std::abort(); }
inline bool getLocalTime(struct tm *, unsigned long) { std::abort(); }
inline String getValue(String, char, int) { std::abort(); }
