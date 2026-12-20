#pragma once

#if defined OLED || defined ST7735_160x80
extern int timeHalfSec;
extern bool gps_mode;

void systemDisp();
void pkgCountDisp();
void pkgLastDisp();
void statisticsDisp();
void gpsDisp();
void radioDisp();
void wifiDisp();
void sensorDisp();
#endif
