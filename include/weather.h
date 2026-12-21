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

// Altitude of the last reported position, written by the WX report owner.
extern float mslAltitude;

// Legacy facades with no caller in the firmware. They read the latest sensor
// snapshot and project it with the last scheduled cycle's summary; they never
// advance the history (taskAPRS runs the cycle through weather/report.h).
// Call only from taskAPRS, which owns that summary. They return zero, with an
// empty output, when the settings are being edited or no matching snapshot
// is available. Legacy callers must supply 300 bytes for APRS and 500 for JSON.
int getRawWx(char *out);
int getRawWx(char *out, size_t capacity);
int getWxJson(char *out, bool average);
int getWxJson(char *out, size_t capacity, bool average);
