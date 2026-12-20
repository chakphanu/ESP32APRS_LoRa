#pragma once

#include "display/runtime.h"

#if defined OLED || defined ST7735_160x80
void systemDisp();
void pkgCountDisp();
void pkgLastDisp();
void statisticsDisp();
void gpsDisp();
void radioDisp();
void wifiDisp();
void sensorDisp();
#endif
