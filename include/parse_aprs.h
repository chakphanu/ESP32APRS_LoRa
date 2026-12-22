
#ifndef APRS_DECODE_H
#define APRS_DECODE_H

#include <Arduino.h>
#include <pbuf.h>

#define PKG_ALL		 0 // Packet is of position type
#define PKG_OBJECT     1 // packet is an object
#define PKG_ITEM       2 // packet is an item
#define PKG_MESSAGE    3 // packet is a message
#define PKG_WX         4 // packet is WX data
#define PKG_TELEMETRY  5 // packet is telemetry
#define PKG_QUERY      6 // packet is a query
#define PKG_STATUS     7 // packet is status

extern const uint8_t Icon_TableA[96][32];
extern const uint8_t Icon_TableB[96][32];

const uint8_t Temperature_Symbol[5] = { 0x60, 0x9E, 0x81, 0x9E, 0x60 };   //Temperature
const uint8_t Humidity_Symbol[5] = { 0x78, 0xEE, 0xE3, 0xEE, 0x78 };   //Humidity
const uint8_t Pressure_Symbol[5] = { 0x46, 0x4A, 0x52, 0x4A, 0x46 };
const uint8_t Rain_Symbol[5] = { 0xAE, 0x4F, 0xAE, 0x4E, 0x2C };
const uint8_t Wind_Symbol[5] = { 0x1E, 0x0E, 0x1A, 0x30, 0x60 };
const uint8_t Squre2_Symbol[5] = { 0x0D, 0x0B, 0x00, 0x00, 0x00 };
const uint8_t Degree_Symbol[5] = { 0x00, 0x06, 0x09, 0x09, 0x06 };

// Stateless. The decoders are in src/aprs/parse_*.cpp.
class ParseAPRS {
	public:
		static int parse_aprs(struct pbuf_t* pb);
		static double direction(double lon0, double lat0, double lon1, double lat1);
		static double distance(double lon0, double lat0, double lon1, double lat1);
		static uint16_t passCode(char *theCall);
};

// Shared application parser, constructed in main.cpp.
extern ParseAPRS aprsParse;

#endif
