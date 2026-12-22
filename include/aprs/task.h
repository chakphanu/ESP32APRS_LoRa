#pragma once

#include <cstdint>

// What a station sends again soon because its settings changed.
enum Reports : uint8_t
{
    IgateReports = 1, DigiReports = 2, TrackerReports = 4, WeatherReport = 8, SystemTelemetry = 16,
    AllReports = 31, // after a start
    // The names, units and factors go out with the next telemetry in a position.
    IgateNames = 32, DigiNames = 64, TrackerNames = 128
};

// For any task. Reports adds up the bits of Reports. Each call starts the wait again, so
// several changes within half a minute give one report.
void reportAgain(uint8_t reports);

extern unsigned long timerAPRS;

void taskAPRS(void *pvParameters);
