/********************************************************************
 *  APRX -- 2nd generation APRS-i-gate with                         *
 *          minimal requirement of esoteric facilities or           *
 *          libraries of any kind beyond UNIX system libc.          *
 *                                                                  *
 * (c) Matti Aarnio - OH2MQK,  2007-2014                            *
 *                                                                  *
 ********************************************************************/
/*
 *	Some parts of this code are copied from:
 *
 *	aprsc
 *
 *	(c) Heikki Hannikainen, OH7LZB <hessu@hes.iki.fi>
 *
 *     This program is licensed under the BSD license, which can be found
 *     in the file LICENSE.
 *	
 */

/* Modified for  APRX by Matti Aarnio, OH2MQK
 * Altered name from  worker.h  to pbuf.h, and
 * dropped about 70% of worker.h stuff...
 */

#ifndef PBUF_H
#define PBUF_H

#include <stddef.h>
#include <stdint.h>

/* maximum length of a callsign on APRS-IS */
#define CALLSIGNLEN_MAX 9

/* a packet buffer */
/* Type flags -- some can happen in combinations: T_CWOP + T_WX / T_CWOP + T_POSITION ... */
#define T_POSITION   (1 << 0) // Packet is of position type
#define T_OBJECT     (1 << 1) // packet is an object
#define T_ITEM       (1 << 2) // packet is an item
#define T_MESSAGE    (1 << 3) // packet is a message
#define T_NWS        (1 << 4) // packet is a NWS message
#define T_WX         (1 << 5) // packet is WX data
#define T_TELEMETRY  (1 << 6) // packet is telemetry
#define T_QUERY      (1 << 7) // packet is a query
#define T_STATUS     (1 << 8) // packet is status 
#define T_USERDEF    (1 << 9) // packet is userdefined
#define T_CWOP       (1 << 10) // packet is recognized as CWOP
#define T_STATCAPA   (1 << 11) // packet is station capability response
#define T_THIRDPARTY (1 << 12)
#define T_WAVE       (1 << 13) // packet is WAVE data
#define T_ALL	     (1 << 15) // set on _all_ packets

#define F_DUPE    	(1 << 0) // Duplicate of a previously seen packet
#define F_HASPOS  	(1 << 1) // This packet has valid parsed position
#define F_HAS_TCPIP	(1 << 2) // There is a TCPIP* in the path
#define F_CSRSPD	(1 << 3)
#define F_ALT		(1 << 4)
#define F_PHG		(1 << 5)
#define F_RNG		(1 << 6)
#define F_UNIT		(1 << 7)
#define F_PARM		(1 << 8)
#define F_EQNS		(1 << 9)
#define F_BITS		(1 << 10)
#define F_TLM		(1 << 11)
#define F_B91TLM	(1 << 12) // Base-91 comment telemetry was found
#define F_KILLED	(1 << 13) // The object or item is no longer in use

#define W_WD	(1 << 0)
#define W_WS	(1 << 1)
#define W_WG	(1 << 2)
#define W_TEMP	(1 << 3)
#define W_R1H	(1 << 4)
#define W_R24H	(1 << 5)
#define W_RMN	(1 << 6)
#define W_HUM	(1 << 7)
#define W_BAR	(1 << 8)
#define W_PAR	(1 << 9)
#define W_UV	(1 << 10)
#define W_SNOW	(1 << 11)
#define W_SOIL_TEMP	(1 << 12)
#define W_SOIL_HUM	(1 << 13)
#define W_WATER_TEMP	(1 << 14)
#define W_WATER_TDS	(1 << 15)
#define W_WATER_LVL	(1 << 16)
#define W_PM25	(1 << 17)
#define W_PM100	(1 << 18)
#define W_CO2	(1 << 19)
#define W_CH2O	(1 << 20)
#define W_TVOC	(1 << 21)

#define O_TEMP	(1 << 0)
#define O_HS	(1 << 1)
#define O_TC	(1 << 2)
#define O_TZ	(1 << 3)
#define O_BAT	(1 << 4)

/// Weather report type.
typedef struct
{
	uint32_t flags;		/* bitmask: one or more of W_* */

	/// Wind gust in km/h.
	double wind_gust;
	/// Wind direction in degrees.
	unsigned int wind_dir;
	/// Wind speed in km/h.
	double wind_speed;

	/// Temperature in degrees Celcius.
	double temp;

	/// Rain from last 1 hour, in millimeters.
	double rain_1h;
	/// Rain from last day, in millimeters.
	double rain_24h;
	/// Rain since midnight, in millimeters.
	double rain_midnight;

	/// Relative humidity percentage.
	double humidity;
	/// Relative inside humidity percentage.
	//unsigned int humidity_in;

	/// Air pressure in millibars.
	double pressure;
	/// Luminosity in watts per square meter.
	unsigned int luminosity;
	unsigned char uv;
	/// The station sent tenths of the humidity, in the field H of this firmware.
	bool humidity_tenths;

	uint16_t snow;          // Snowfall (in mm.) in the last 24 hours
    float soil_temp;        // Soil Temperature (Celsius)
    float soil_moisture; // Soil Moisture (0-40%VWC)
    float water_temp;       // Water Temperature (Celsius)
    uint16_t water_tds;     // Water TDS(Total Dissolved Solids) 0-1000ppm
    uint16_t water_level;   // Water Level (in mm.)
    uint16_t pm25;          // Ordure PM 2.5 (0~1000μg/m³)
    uint16_t pm100;         // Ordure PM 10 (0~1000μg/m³)
    uint32_t co2;           // Co2 (ppm)
    uint16_t ch2o;           // F,f Formaldehyde(CH2O) F=0-9999,f,1000-2000 μg/m³
    uint16_t tvoc;         // (0~2000μg/m³)

	/// Show depth increasement from last day, in millimeters.
	//double* snow_24h;

	/// Software type indicator.
	//char* soft;
} fap_wx_report_t;

/// Wave ocean report type.
typedef struct
{
	uint8_t flags;		/* bitmask: one or more of O_* */
	/// Temperature in degrees Celcius.
	double Temp;
	/// significant wave heigh -> cm
	double Hs;
	// Mean zero up-crossing period Tz/10 -> Sec
	double Tz;
	// Average crest period Tc/10 -> Sec.
	double Tc;
	/// Battery Bat/100 -> Volte
	double Bat;

} fap_wave_report_t;


/// Telemetry report type.
typedef struct
{
	/// Id of report.
	unsigned int seq;
	float val[5];
	/// Bit n is set if the T# report has a number for val[n].
	uint8_t valid;
	/// Telemetry bits as ASCII 0s and 1s. Unknowns are marked with question marks.
	uint8_t bits;
	uint8_t bitsFlag;
	bool bits_set; // the packet carried the binary/bits channel
} fap_telemetry_t;

typedef struct
{
	char val[5][10];
} fap_telemetry_unit;

typedef struct
{
	float val[15];
} fap_telemetry_eqns;


typedef struct
{
	char val[5][10];
} fap_telemetry_parm;

typedef struct {
	const char* body;          /* message body */
	const char* msgid;

	int body_len;
	int msgid_len;
	int is_ack;
	int is_rej;
} aprs_message_t;

// What the parser reports. ParseAPRS::parse_aprs() clears it first, so the
// report depends on the packet alone, also when a caller uses a pbuf_t again.
//
// comment, srcname, msg.body and msg.msgid borrow bytes of AprsPacket::data in
// the same pbuf_t. They are valid until the next packet is loaded there or the
// pbuf_t ends. A copy of a pbuf_t still points into the original. To keep a
// text longer, or to hand it to another task, copy the bytes.
struct AprsResult {
	uint16_t packettype;	/* bitmask: one or more of T_* */
	uint16_t flags;		/* bitmask: one or more of F_* */
	const char *refusal;	/* static text: the check that refused the packet, or NULL */

	char *comment;		/* NUL terminated, NULL when empty */
	unsigned int comment_len;

	const char *srcname;	/* object or item name, not terminated, or NULL */
	uint8_t srcname_len;	/* 1..9 */

	aprs_message_t msg;	/* borrowed text, not terminated */

	float lat;	/* with F_HASPOS: degrees, north and east are positive */
	float lng;

	/// Digits of the minutes that the station left out, 0 to 4: the position is
	/// the middle of an area that is 0.1, 1, 10 or 60 minutes wide.
	uint8_t pos_ambiguity;
	/// Position resolution in meters.
	double pos_resolution;

	/// Zero if GPS has no fix, one if it has.
	unsigned char gps_fix_status;
	/// Radio range of the station in km.
	unsigned short radio_range;
	/// TX power, antenna height, antenna gain and possibly beacon rate.
	char phg[6];

	/// Altitude in meters.
	double altitude;
	/// Course in degrees, zero is unknown and 360 is north.
	unsigned short course;
	/// Land speed in km/h.
	double speed;

	/// Weather report.
	fap_wx_report_t wx_report;

	// Wave report
	fap_wave_report_t wave_report;

	/// Telemetry report.
	fap_telemetry_t telemetry;
	/// Number of analog channels in the Base-91 comment telemetry (0..5).
	uint8_t b91_ch;
	/// Base-91 comment telemetry included the 8-bit binary channel.
	bool b91_bits;
	fap_telemetry_parm tlm_parm;
	fap_telemetry_unit tlm_unit;
	fap_telemetry_eqns tlm_eqns;

	char symbol[3]; /* 2(+1) chars of symbol, if any, NUL for not found */
};

// What the caller provides: one TNC2 line in data and the parts of its header.
// All pointers point into data. The line has no line end, and data[packet_len]
// is NUL.
//
// The parser changes this part too. It joins the comment in place when it takes
// a field out, so data is no longer the received line afterwards. For a third
// party packet the header pointers move to the enclosed header, and for a
// message dstname is the addressee. Load the line again before another parse.
struct AprsPacket {
	int packet_len;		/* length of the line, less than sizeof(data) */
	int buf_len;		/* the length of this buffer */

	const char *srccall_end;   /* source callsign with SSID */
	const char *dstcall_end_or_ssid;   /* end of dest callsign (without SSID) */
	const char *dstcall_end;   /* end of dest callsign with SSID */
	const char *info_start;    /* pointer to start of info field */
	const char *dstname;       /* destination callsign, not terminated */
	uint8_t dstname_len;       /* its length including SSID */

	char data[300];
};

struct pbuf_t : AprsResult, AprsPacket {
};

#endif
