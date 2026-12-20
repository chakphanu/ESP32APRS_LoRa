#pragma once

#include <Arduino.h>

String getTimeStamp();
String trk_gps_postion(String comment);
String trk_fix_position(String comment);
String igate_position(double lat, double lon, double alt, String comment);
String digi_position(double lat, double lon, double alt, String comment);
String wx_report(double lat, double lon, double alt, String comment);

void tracker_status(char *text);
void igate_status(char *text);
void digi_status(char *text);
