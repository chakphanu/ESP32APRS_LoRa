#pragma once

#ifdef LOG_FILE
#include "storage/weather_log.h"
void logTracker(double lat, double lon, double speed, double course);
void logTracker(const fw::position::PositionData &fix);
void logIGate(double lat, double lon, double speed, double course);
void logIGate(const fw::position::PositionData &fix);
void logDigi(double lat, double lon, double speed, double course);
void logDigi(const fw::position::PositionData &fix);
void logWeather(const fw::storage::WeatherLog &report);
#endif
