/*
 Name:		ESP32APRS T-TWR Plus
 Created:	13-10-2023 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "main.h"
#ifndef WEBSERVICE_H
#define WEBSERVICE_H

#include <Update.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <time.h>
#include <TimeLib.h>
#include "LITTLEFS.h"
#include "message.h"
#include "network/aprs_is.h"
#include "app/tasks.h"
#include "board/power_state.h"
#include "aprs/telemetry.h"
#include "web/events.h"
#include "web/live.h"

//const char ADC_ATTEN[4][19] = {"0dB (100-950mV)", "2.5dB (100-1250mV)", "6dB (150-1750mV)", "11dB (150-2450mV)"};

#define PATH_LEN 17
const char PATH_NAME[PATH_LEN][15] = {"OFF", "DST-TRACE 1", "DST-TRACE 2", "DST-TRACE 3", "DST-TRACE 4", "TRACE1-1", "TRACE2-2", "TRACE3-3", "WIDE1-1","RFONLY","RELAY","GATE","ECHO","UserDefine 1","UserDefine 2","UserDefine 3","UserDefine 4"};


// ใช้ตัวแปรโกลบอลในไฟล์ main.cpp
extern digiTLMType digiTLM;
extern String RF_VERSION;
extern bool webServiceBegin;
extern fs::LITTLEFSFS LITTLEFS;

#ifdef __cplusplus
extern "C"
{
#endif
	uint8_t temprature_sens_read();
#ifdef __cplusplus
}
#endif
uint8_t temprature_sens_read();

void serviceHandle();
// void setHTML(byte page);
// void handle_root();
// void handle_setting();
// void handle_service();
// void handle_system();
// void handle_firmware();
// void handle_default();
void webService();
// void handle_radio();
// extern void RF_MODULE(bool boot);
void event_lastHeard(bool gethtml=false);
String event_chatMessage(bool gethtml=false);

#endif
