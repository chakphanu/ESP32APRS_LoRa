#pragma once

#ifdef LOG_FILE
void logTracker(double lat, double lon, double speed, double course);
void logIGate(double lat, double lon, double speed, double course);
void logDigi(double lat, double lon, double speed, double course);
void logWeather(double lat, double lon, double speed, double course);
#endif
