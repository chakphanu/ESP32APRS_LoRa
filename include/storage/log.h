#pragma once

#include "storage/weather_log.h"

#ifdef LOG_FILE
// Each row goes to the RAM log store, and to a monthly file in LittleFS when
// LOG_FLASH is set. Each row records the given position and the system time.
// Only taskGPS sets the clock from GNSS. A fixed row takes its motion estimate
// from the latest GNSS publication.
void logTracker(const fw::position::PositionData &row);
void logIGate(const fw::position::PositionData &row);
void logDigi(const fw::position::PositionData &row);
void logWeather(const fw::storage::WeatherLog &report);
#else
inline void logTracker(const fw::position::PositionData &) {}
inline void logIGate(const fw::position::PositionData &) {}
inline void logDigi(const fw::position::PositionData &) {}
inline void logWeather(const fw::storage::WeatherLog &) {}
#endif
