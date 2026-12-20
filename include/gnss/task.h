#pragma once

#include <time.h>

class TinyGPSPlus;
extern TinyGPSPlus gps;

extern unsigned long timerGPS;
extern int nmea_idx;

void taskGPS(void *pvParameters);
// Creates the GNSS reader task on demand (setup and when enabled from the web UI).
void gnssStartTask();
void GPS_INIT();

time_t setGpsTime();
time_t getGpsTime();

void sendGnssBootCommand();
