#pragma once
#include <ctime>
inline time_t now() { return 60; }
inline int day(time_t) { return 1; }
inline int hour(time_t) { return 0; }
inline int minute(time_t) { return 1; }
inline int second(time_t) { return 0; }
