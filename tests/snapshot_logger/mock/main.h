#pragma once
#include <Arduino.h>
#include "config.h"
#define LOG_FLASH (1 << 5)
const char WX_SENSOR[26][19] = {"Wind Course", "Wind Speed", "Wind Gust", "Temperature", "Rain 1hr", "Rain 24hr", "Rain Midnight", "Humidity", "Barometric", "Luminosity", "Snow", "Soil Temperature", "Soil Humidity", "Water Temperature", "Water TDS", "Water Level", "PM 2.5", "PM 10", "Co2", "CH2O", "TVOC", "UV", "SOUND", "VBAT", "IBAT", "VSOLAR"};
