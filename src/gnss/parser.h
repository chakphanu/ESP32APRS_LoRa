#pragma once

#include <TinyGPS++.h>

// The NMEA parser. Only taskGPS feeds and reads it; every other domain reads
// the published fw::gnss position snapshot (position/gnss.h).
extern TinyGPSPlus gps;
