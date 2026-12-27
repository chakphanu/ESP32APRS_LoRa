#pragma once

#include <time.h>

extern unsigned long timerGPS;

void taskGPS(void *pvParameters);
// Creates the GNSS reader task on demand (setup and when enabled from the web UI).
void gnssStartTask();
// Boot retries leave an existing reader and any concurrent UART preparation alone.
// False when another caller is still starting it or creation failed.
bool gnssEnsureTask();
void GPS_INIT();

void sendGnssBootCommand();
