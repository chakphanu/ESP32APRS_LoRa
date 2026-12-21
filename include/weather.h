/*
 Name:		ESP32APRS T-TWR Plus
 Created:	13-10-2023 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#pragma once

#include <stddef.h>
#include "weather/data.h"

class String;

extern WeatherData weather;
extern float mslAltitude;

// Prefer the capacity overloads. A nonempty buffer starts a report cycle
// and advances its history even if formatting later runs out of space.
// Legacy callers must supply 300 bytes for APRS and 500 for JSON.
int getRawWx(char *out);
int getRawWx(char *out, size_t capacity);
int getWxJson(char *out, bool average);
int getWxJson(char *out, size_t capacity, bool average);
bool getCSV2Wx(String stream);
void getSensor(uint32_t type, float *value, int field, bool average);
void getSensor(uint32_t type, uint16_t *value, int field, bool average);
void getSensor(uint32_t type, uint32_t *value, int field, bool average);
