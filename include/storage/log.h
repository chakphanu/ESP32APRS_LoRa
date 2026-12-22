#pragma once

#ifdef LOG_FILE
#include "storage/weather_log.h"
// Each row goes to the RAM log store, and to a monthly file in LittleFS when
// LOG_FLASH is set. Each row records the given position. A GNSS row also drives the clock sync
// and the motion estimate. A fixed row (fw::position::fixed) takes both from
// the latest GNSS publication instead, as the legacy logger did.
void logTracker(const fw::position::PositionData &row);
void logIGate(const fw::position::PositionData &row);
void logDigi(const fw::position::PositionData &row);
void logWeather(const fw::storage::WeatherLog &report);
#endif
