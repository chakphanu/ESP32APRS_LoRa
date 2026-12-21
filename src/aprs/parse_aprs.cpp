#include <Arduino.h>
#include <math.h>
#include <parse_aprs.h>
#include <string.h>
#include <pbuf.h>
#include "aprs/telemetry_owner.h"
#include "position_format.h"

#define debug 0

// #define log_d(...) Serial.printf(__VA_ARGS__)     //DPRINT is a macro, debug print
//#define log_d
// #define log_d Serial.printf

/// Max amount of path elements.
#define MAX_DIGIS 8

/// Nautical miles per hour to kilometers per hour.
#define KNOT_TO_KMH 1.852

/// Miles per hour to kilometers per hour.
#define MPH_TO_KMH 1.609344

/// Kilometers per hour to meters per second.
#define KMH_TO_MS 10.0 / 36.0

/// Miles per hout to meters per second.
#define MPH_TO_MS (MPH_TO_KMH * KMH_TO_MS)

/// Feets to meters.
#define FT_TO_M 0.3048

/// Fahrenheit to celcius degrees.
#define FAHRENHEIT_TO_CELCIUS(x) ((x - 32.0) / 1.8)

/// Hundredths of an inch to millimeters
#define HINCH_TO_MM 0.254

/// The magic constant.
// #define PI 3.14159265
/// Degrees to radians.
#define DEG2RAD(x) (x / 360 * 2 * PI)
/// Radians to degrees.
#define RAD2DEG(x) (x * (180 / PI))

/*
 *	Check if the given character is a valid symbol table identifier
 *	or an overlay character. The set is different for compressed
 *	and uncompressed packets - the former has the overlaid number (0-9)
 *	replaced with n-j.
 */

double ParseAPRS::direction(double lon0, double lat0, double lon1, double lat1)
{
	double direction;

	/* Convert degrees into radians. */
	lon0 = DEG2RAD(lon0);
	lat0 = DEG2RAD(lat0);
	lon1 = DEG2RAD(lon1);
	lat1 = DEG2RAD(lat1);

	/* Direction from Aviation Formulary V1.42 by Ed Williams by way of
	 * http://mathforum.org/library/drmath/view/55417.html */
	direction = atan2(sin(lon1 - lon0) * cos(lat1), cos(lat0) * sin(lat1) - sin(lat0) * cos(lat1) * cos(lon1 - lon0));
	if (direction < 0)
	{
		/* Make direction positive. */
		direction += 2 * PI;
	}

	return RAD2DEG(direction);
}

double ParseAPRS::distance(double lon0, double lat0, double lon1, double lat1)
{
	double dlon;
	double dlat;
	double a, c;
	/* Convert degrees into radians. */
	lon0 = DEG2RAD(lon0);
	lat0 = DEG2RAD(lat0);
	lon1 = DEG2RAD(lon1);
	lat1 = DEG2RAD(lat1);

	/* Use the haversine formula for distance calculation
	 * http://mathforum.org/library/drmath/view/51879.html */
	dlon = lon1 - lon0;
	dlat = lat1 - lat0;
	a = pow(sin(dlat / 2), 2) + cos(lat0) * cos(lat1) * pow(sin(dlon / 2), 2);
	c = 2 * atan2(sqrt(a), sqrt(1 - a));

	return c * 6366.71; /* in kilometers */
}

String ParseAPRS::deg2lon(double deg)
{
	char sign;
	if (deg > 0.0F)
	{
		sign = 'E';
	}
	else
	{
		sign = 'W';
		deg *= -1;
	}
	uint id = (uint)floor(deg);
	uint im = (uint)((deg - (double)id) * 60);
	uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
	if (imm >= 100) { imm = 0; im++; }
	if (im >= 60)   { im = 0;  id++; }
	char dmm[10];
	sprintf(dmm, "%03d%02d.%02d%c", id, im, imm, sign);
	return String(dmm);
}

String ParseAPRS::deg2lat(double deg)
{
	char sign;
	if (deg > 0.0F)
	{
		sign = 'N';
	}
	else
	{
		sign = 'S';
		deg *= -1;
	}

	uint id = (uint)floor(deg);
	uint im = (uint)((deg - (double)id) * 60);
	uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
	if (imm >= 100) { imm = 0; im++; }
	if (im >= 60)   { im = 0;  id++; }
	char dmm[10];
	sprintf(dmm, "%02d%02d.%02d%c", id, im, imm, sign);
	return String(dmm);
}

float ParseAPRS::filter_lat2rad(float lat)
{
	return (lat * (M_PI / 180.0));
}

float ParseAPRS::filter_lon2rad(float lon)
{
	return (lon * (M_PI / 180.0));
}

int ParseAPRS::valid_sym_table_compressed(char c)
{
	return fw::aprs::isCompressedSymbolTable(c);
}

int ParseAPRS::valid_sym_table_uncompressed(char c)
{
	return (c == '/' || c == '\\' || (c >= 0x41 && c <= 0x5A) || (c >= 0x30 && c <= 0x39)); /* [\/\\A-Z0-9] */
}

/*
 *	Fill the pbuf_t structure with a parsed position and
 *	symbol table & code. Also does range checking for lat/lng
 *	and pre-calculates cosf(lat) for range filters.
 */

int ParseAPRS::pbuf_fill_pos(struct pbuf_t *pb, const float lat, const float lng, const char sym_table, const char sym_code)
{
	int bad = 0;
	/* symbol table and code */
	pb->symbol[0] = sym_table;
	pb->symbol[1] = sym_code;
	pb->symbol[2] = 0;

	/* Is it perhaps a weather report ? */
	// if (sym_code == '_' && (sym_table == '/' || sym_table == '\\'))
	//	pb->packettype |= T_WX;
	// if (sym_code == '@' && (sym_table == '/' || sym_table == '\\'))
	//	pb->packettype |= T_WX;	/* Hurricane */

	bad |= (lat < -89.9 && -0.0001 <= lng && lng <= 0.0001);
	bad |= (lat > 89.9 && -0.0001 <= lng && lng <= 0.0001);

	if (-0.0001 <= lat && lat <= 0.0001)
	{
		bad |= (-0.0001 <= lng && lng <= 0.0001);
		bad |= (-90.01 <= lng && lng <= -89.99);
		bad |= (89.99 <= lng && lng <= 90.01);
	}

	if (bad || lat < -90.0 || lat > 90.0 || lng < -180.0 || lng > 180.0)
	{
		if (debug)
			printf("\tposition out of range: lat %.3f lng %.3f", lat, lng);

		return 0; /* out of range */
	}

	if (debug)
		printf("\tposition ok: lat %.3f lng %.3f", lat, lng);

	/* Pre-calculations for A/R/F/M-filter tests */
	// pb->lat     = filter_lat2rad(lat);  /* deg-to-radians */
	// pb->cos_lat = cosf(pb->lat);        /* used in range filters */
	// pb->lng     = filter_lon2rad(lng);  /* deg-to-radians */
	pb->lat = lat;
	pb->lng = lng;

	pb->flags |= F_HASPOS; /* the packet has positional data */

	return 1;
}

/*
 *	Parse symbol from destination callsign
 */
int ParseAPRS::get_symbol_from_dstcall_twochar(const char c1, const char c2, char *sym_table, char *sym_code)
{
	// hlog(LOG_DEBUG, "\ttwochar %c %c", c1, c2);
	if (c1 == 'B')
	{
		if (c2 >= 'B' && c2 <= 'P')
		{
			*sym_table = '/';
			*sym_code = c2 - 'B' + '!';
			return 1;
		}
		return 0;
	}

	if (c1 == 'P')
	{
		if (c2 >= '0' && c2 <= '9')
		{
			*sym_table = '/';
			*sym_code = c2;
			return 1;
		}
		if (c2 >= 'A' && c2 <= 'Z')
		{
			*sym_table = '/';
			*sym_code = c2;
			return 1;
		}
		return 0;
	}

	if (c1 == 'M')
	{
		if (c2 >= 'R' && c2 <= 'X')
		{
			*sym_table = '/';
			*sym_code = c2 - 'R' + ':';
			return 1;
		}
		return 0;
	}

	if (c1 == 'H')
	{
		if (c2 >= 'S' && c2 <= 'X')
		{
			*sym_table = '/';
			*sym_code = c2 - 'S' + '[';
			return 1;
		}
		return 0;
	}

	if (c1 == 'L')
	{
		if (c2 >= 'A' && c2 <= 'Z')
		{
			*sym_table = '/';
			*sym_code = c2 - 'A' + 'a';
			return 1;
		}
		return 0;
	}

	if (c1 == 'J')
	{
		if (c2 >= '1' && c2 <= '4')
		{
			*sym_table = '/';
			*sym_code = c2 - '1' + '{';
			return 1;
		}
		return 0;
	}

	if (c1 == 'O')
	{
		if (c2 >= 'B' && c2 <= 'P')
		{
			*sym_table = '\\';
			*sym_code = c2 - 'B' + '!';
			return 1;
		}
		return 0;
	}

	if (c1 == 'A')
	{
		if (c2 >= '0' && c2 <= '9')
		{
			*sym_table = '\\';
			*sym_code = c2;
			return 1;
		}
		if (c2 >= 'A' && c2 <= 'Z')
		{
			*sym_table = '\\';
			*sym_code = c2;
			return 1;
		}
		return 0;
	}

	if (c1 == 'N')
	{
		if (c2 >= 'R' && c2 <= 'X')
		{
			*sym_table = '\\';
			*sym_code = c2 - 'R' + ':';
			return 1;
		}
		return 0;
	}

	if (c1 == 'D')
	{
		if (c2 >= 'S' && c2 <= 'X')
		{
			*sym_table = '\\';
			*sym_code = c2 - 'S' + '[';
			return 1;
		}
		return 0;
	}

	if (c1 == 'S')
	{
		if (c2 >= 'A' && c2 <= 'Z')
		{
			*sym_table = '\\';
			*sym_code = c2 - 'A' + 'a';
			return 1;
		}
		return 0;
	}

	if (c1 == 'Q')
	{
		if (c2 >= '1' && c2 <= '4')
		{
			*sym_table = '\\';
			*sym_code = c2 - '1' + '{';
			return 1;
		}
		return 0;
	}

	return 0;
}

int ParseAPRS::get_symbol_from_dstcall(struct pbuf_t *pb, char *sym_table, char *sym_code)
{
	const char *d_start;
	char type;
	char overlay;
	int sublength;
	int numberid;

	/* check that the destination call exists and is of the right size for symbol */
	d_start = pb->srccall_end + 1;
	if (pb->dstcall_end_or_ssid - d_start < 5)
		return 0; /* too short */

	/* length of the parsed string */
	sublength = pb->dstcall_end_or_ssid - d_start - 3;
	if (sublength > 3)
		sublength = 3;

#ifdef DEBUG_PARSE_APRS
	if (debug)
		printf("\tget_symbol_from_dstcall: %.*s (%d)", (int)(pb->dstcall_end_or_ssid - d_start), d_start, sublength);
#endif

	if (strncmp(d_start, "GPS", 3) != 0 && strncmp(d_start, "SPC", 3) != 0 && strncmp(d_start, "SYM", 3) != 0)
		return 0;

	// hlog(LOG_DEBUG, "\ttesting %c %c %c", d_start[3], d_start[4], d_start[5]);
	if (!isalnum(d_start[3]) || !isalnum(d_start[4]))
		return 0;

	if (sublength == 3 && !isalnum(d_start[5]))
		return 0;

	type = d_start[3];

	if (sublength == 3)
	{
		if (type == 'C' || type == 'E')
		{
			if (!isdigit(d_start[4]))
				return 0;
			if (!isdigit(d_start[5]))
				return 0;
			numberid = (d_start[4] - 48) * 10 + (d_start[5] - 48);

			*sym_code = numberid + 32;
			if (type == 'C')
				*sym_table = '/';
			else
				*sym_table = '\\';

#ifdef DEBUG_PARSE_APRS
			if (debug)
				printf("\tnumeric symbol id in dstcall: %.*s: table %c code %c",
					   (int)(pb->dstcall_end_or_ssid - d_start - 3), d_start + 3, *sym_table, *sym_code);
#endif
			return 1;
		}
		else
		{
			/* secondary symbol table, with overlay
			 * Check first that we really are in the secondary symbol table
			 */
			overlay = d_start[5];
			if ((type == 'O' || type == 'A' || type == 'N' ||
				 type == 'D' || type == 'S' || type == 'Q') &&
				isalnum(overlay))
			{
				return get_symbol_from_dstcall_twochar(d_start[3], d_start[4], sym_table, sym_code);
			}
			return 0;
		}
	}
	else
	{
		// primary or secondary table, no overlay
		return get_symbol_from_dstcall_twochar(d_start[3], d_start[4], sym_table, sym_code);
	}

	return 0;
}

/*
 *	Parse NMEA position packets.
 */

int ParseAPRS::parse_aprs_nmea(struct pbuf_t *pb, const char *body, const char *body_end)
{
	float lat, lng;
	const char *latp, *lngp;
	int i, la, lo;
	char lac, loc;
	char sym_table, sym_code;

	if (memcmp(body, "ULT", 3) == 0)
	{
		/* Ah..  "$ULT..." - that is, Ultimeter 2000 weather instrument */
		pb->packettype |= T_WX;
		return 1;
	}

	lat = lng = 0.0;
	latp = lngp = NULL;

	/* NMEA sentences to understand:
	   $GPGGA  Global Positioning System Fix Data
	   $GPGLL  Geographic Position, Latitude/Longitude Data
	   $GPRMC  Remommended Minimum Specific GPS/Transit Data
	   $GPWPT  Way Point Location ?? (bug in APRS specs ?)
	   $GPWPL  Waypoint Load (not in APRS specs, but in NMEA specs)
	   $PNTS   Seen on APRS-IS, private sentense based on NMEA..
	   $xxTLL  Not seen on radio network, usually $RATLL - Target positions
			   reported by RAdar.
	 */

	if (memcmp(body, "GPGGA,", 6) == 0)
	{
		/* GPGGA,175059,3347.4969,N,11805.7319,W,2,12,1.0,6.8,M,-32.1,M,,*7D
		//   v=1, looks fine
		// GPGGA,000000,5132.038,N,11310.221,W,1,09,0.8,940.0,M,-17.7,,
		//   v=1, timestamp odd, coords look fine
		// GPGGA,,,,,,0,00,,,,,,,*66
		//   v=0, invalid
		// GPGGA,121230,4518.7931,N,07322.3202,W,2,08,1.0,40.0,M,-32.4,M,,*46
		//   v=2, looks valid ?
		// GPGGA,193115.00,3302.50182,N,11651.22581,W,1,08,01.6,00465.90,M,-32.891,M,,*5F
		// $GPGGA,hhmmss.dd,xxmm.dddd,<N|S>,yyymm.dddd,<E|W>,v,
		//        ss,d.d,h.h,M,g.g,M,a.a,xxxx*hh<CR><LF>
		*/

		latp = body + 6; // over the keyword
		while (latp < body_end && *latp != ',')
			latp++; // scan over the timestamp
		if (*latp == ',')
			latp++; // .. and into latitude.
		lngp = latp;
		while (lngp < body_end && *lngp != ',')
			lngp++;
		if (*lngp == ',')
			lngp++;
		if (*lngp != ',')
			lngp++;
		if (*lngp == ',')
			lngp++;

		/* latp, and lngp  point to start of latitude and longitude substrings
		// respectively.
		*/
	}
	else if (memcmp(body, "GPGLL,", 6) == 0)
	{
		/* $GPGLL,xxmm.dddd,<N|S>,yyymm.dddd,<E|W>,hhmmss.dd,S,M*hh<CR><LF>  */
		latp = body + 6; // over the keyword
		lngp = latp;
		while (lngp < body_end && *lngp != ',') // over latitude
			lngp++;
		if (*lngp == ',')
			lngp++; // and lat designator
		if (*lngp != ',')
			lngp++; // and lat designator
		if (*lngp == ',')
			lngp++;
		/* latp, and lngp  point to start of latitude and longitude substrings
		// respectively
		*/
	}
	else if (memcmp(body, "GPRMC,", 6) == 0)
	{
		/* $GPRMC,hhmmss.dd,S,xxmm.dddd,<N|S>,yyymm.dddd,<E|W>,s.s,h.h,ddmmyy,d.d, <E|W>,M*hh<CR><LF>
		// ,S, = Status:  'A' = Valid, 'V' = Invalid
		//
		// GPRMC,175050,A,4117.8935,N,10535.0871,W,0.0,324.3,100208,10.0,E,A*3B
		// GPRMC,000000,V,0000.0000,0,00000.0000,0,000,000,000000,,*01/It wasn't me :)
		//    invalid..
		// GPRMC,000043,V,4411.7761,N,07927.0448,W,0.000,0.0,290697,10.7,W*57
		// GPRMC,003803,A,3347.1727,N,11812.7184,W,000.0,000.0,140208,013.7,E*67
		// GPRMC,050058,A,4609.1143,N,12258.8184,W,0.000,0.0,100208,18.0,E*5B
		*/

		latp = body + 6; // over the keyword
		while (latp < body_end && *latp != ',')
			latp++; // scan over the timestamp
		if (*latp == ',')
			latp++; // .. and into VALIDITY
		if (*latp != 'A' && *latp != 'V')
			return 0; // INVALID !
		if (*latp != ',')
			latp++;
		if (*latp == ',')
			latp++;

		/* now it points to latitude substring */
		lngp = latp;
		while (lngp < body_end && *lngp != ',')
			lngp++;

		if (*lngp == ',')
			lngp++;
		if (*lngp != ',')
			lngp++;
		if (*lngp == ',')
			lngp++;

		/* latp, and lngp  point to start of latitude and longitude substrings
		// respectively.
		*/
	}
	else if (memcmp(body, "GPWPL,", 6) == 0)
	{
		/* $GPWPL,4610.586,N,00607.754,E,4*70
		// $GPWPL,4610.452,N,00607.759,E,5*74
		*/
		latp = body + 6;
	}
	else if (memcmp(body, "PNTS,1,", 7) == 0)
	{ /* PNTS version 1 */
		/* $PNTS,1,0,11,01,2002,231932,3539.687,N,13944.480,E,0,000,5,Roppongi UID RELAY,000,1*35
		// $PNTS,1,0,14,01,2007,131449,3535.182,N,13941.200,E,0,0.0,6,Oota-Ku KissUIDigi,000,1*1D
		// $PNTS,1,0,17,02,2008,120824,3117.165,N,13036.481,E,49,059,1,Kagoshima,000,1*71
		// $PNTS,1,0,17,02,2008,120948,3504.283,N,13657.933,E,00,000.0,6,,000,1*36
		//
		// From Alinco EJ-41U Terminal Node Controller manual:
		//
		// 5-4-7 $PNTS
		// This is a private-sentence based on NMEA-0183.  The data contains date,
		// time, latitude, longitude, moving speed, direction, altitude plus a short
		// message, group codes, and icon numbers. The EJ-41U does not analyze this
		// format but can re-structure it.
		// The data contains the following information:
		//  l $PNTS Starts the $PNTS sentence
		//  l version
		//  l the registered information. [0]=normal geographical location data.
		//    This is the only data EJ-41U can re-structure. [s]=Initial position
		//    for the course setting [E]=ending position for the course setting
		//    [1]=the course data between initial and ending [P]=the check point
		//    registration [A]=check data when the automatic position transmission
		//    is set OFF [R]=check data when the course data or check point data is
		//    received.
		//  l dd,mm,yyyy,hhmmss: Date and time indication.
		//  l Latitude in DMD followed by N or S
		//  l Longitude in DMD followed by E or W
		//  l Direction: Shown with the number 360 degrees divided by 64.
		//    00 stands for true north, 16 for east. Speed in Km/h
		//  l One of 15 characters [0] to [9], [A] to [E].
		//    NTSMRK command determines this character when EJ-41U is used.
		//  l A short message up to 20 bites. Use NTSMSG command to determine this message.
		//  l A group code: 3 letters with a combination of [0] to [9], [A] to [Z].
		//    Use NTSGRP command to determine.
		//  l Status: [1] for usable information, [0] for non-usable information.
		//  l *hh<CR><LF> the check-sum and end of PNTS sentence.
		*/

		if (body + 55 > body_end)
		{
			log_d("body too short");
			return 0; /* Too short.. */
		}
		latp = body + 7; /* Over the keyword */
		/* Accept any registered information code */
		if (*latp++ == ',')
			return 0;
		if (*latp++ != ',')
			return 0;
		/* Scan over date+time info */
		while (*latp != ',' && latp <= body_end)
			++latp;
		if (*latp == ',')
			++latp;
		while (*latp != ',' && latp <= body_end)
			++latp;
		if (*latp == ',')
			++latp;
		while (*latp != ',' && latp <= body_end)
			++latp;
		if (*latp == ',')
			++latp;
		while (*latp != ',' && latp <= body_end)
			++latp;
		if (*latp == ',')
			++latp;
		/* now it points to latitude substring */
		lngp = latp;
		while (lngp < body_end && *lngp != ',')
			lngp++;

		if (*lngp == ',')
			lngp++;
		if (*lngp != ',')
			lngp++;
		if (*lngp == ',')
			lngp++;

			/* latp, and lngp  point to start of latitude and longitude substrings
			// respectively.
			*/
#if 1
	}
	else if (memcmp(body, "GPGSA,", 6) == 0 ||
			 memcmp(body, "GPVTG,", 6) == 0 ||
			 memcmp(body, "GPGSV,", 6) == 0)
	{
		/* Recognized but ignored */
		return 1;
#endif
	}

	if (!latp || !lngp)
	{
		if (debug)
			fprintf(stderr, "Unknown NMEA: '%.11s' %.*s", pb->data, (int)(body_end - body), body);
		return 0; /* Well..  Not NMEA frame */
	}

	// hlog(LOG_DEBUG, "NMEA parsing: %.*s", (int)(body_end - body), body);
	// hlog(LOG_DEBUG, "     lat=%.10s   lng=%.10s", latp, lngp);

	i = sscanf(latp, "%2d%f,%c,", &la, &lat, &lac);
	if (i != 3)
		return 0; // parse failure

	i = sscanf(lngp, "%3d%f,%c,", &lo, &lng, &loc);
	if (i != 3)
		return 0; // parse failure

	if (lac != 'N' && lac != 'S' && lac != 'n' && lac != 's')
		return 0; // bad indicator value
	if (loc != 'E' && loc != 'W' && loc != 'e' && loc != 'w')
		return 0; // bad indicator value

	// hlog(LOG_DEBUG, "   lat: %c %2d %7.4f   lng: %c %2d %7.4f",
	//                 lac, la, lat, loc, lo, lng);

	lat = (float)la + lat / 60.0;
	lng = (float)lo + lng / 60.0;

	if (lac == 'S' || lac == 's')
		lat = -lat;
	if (loc == 'W' || loc == 'w')
		lng = -lng;

	pb->packettype |= T_POSITION;

	// Parse symbol from destination callsign
	get_symbol_from_dstcall(pb, &sym_table, &sym_code);
#ifdef DEBUG_PARSE_APRS
	if (debug)
	{
		printf("\tget_symbol_from_dstcall: %.*s => %c%c",
			   (int)(pb->dstcall_end_or_ssid - pb->srccall_end - 1), pb->srccall_end + 1, sym_table, sym_code);
	}
#endif

	return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
}

static bool parseTelemetryBits(const char *bits, const char *end, uint8_t &value)
{
	if (end - bits < 8)
		return false;
	uint8_t parsed = 0;
	for (int i = 0; i < 8; ++i)
	{
		if (bits[i] != '0' && bits[i] != '1')
			return false;
		parsed = (uint8_t)((parsed << 1) | (bits[i] - '0'));
	}
	value = parsed;
	return true;
}

// Old position telemetry added an extra leading comma when sensor slot 1
// was disabled. Only normalize the full legacy field count and padding.
static const char *telemetryMetadataStart(const char *body, const char *&end, bool equations)
{
	const char *start = body + 5;
	while (end > start && (end[-1] == ' ' || end[-1] == '\r' || end[-1] == '\n' || end[-1] == '\0'))
		--end;
	if (start == end || *start != ',')
		return start;

	// At least one disabled analog slot plus eight empty digital labels,
	// or the final identity equation for a disabled analog slot.
	const char *padding = equations ? ",0,1,0" : ",,,,,,,,,";
	const size_t paddingLen = strlen(padding);
	if (static_cast<size_t>(end - start) < paddingLen || memcmp(end - paddingLen, padding, paddingLen) != 0)
		return start;

	int commas = 0;
	for (const char *p = start; p < end; ++p)
	{
		if (*p == ',')
		{
			// The old equation formatter emitted every coefficient.
			if (equations && p != start && p[-1] == ',')
				return start;
			++commas;
		}
	}
	return commas == (equations ? 15 : 13) ? start + 1 : start;
}

// An empty or missing field has length zero. Advance past just one comma.
static size_t nextTelemetryField(const char *&cursor, const char *end, const char *&field)
{
	field = cursor;
	const char *comma = static_cast<const char *>(memchr(cursor, ',', end - cursor));
	cursor = comma ? comma + 1 : end;
	return (comma ? comma : end) - field;
}

static void parseTelemetryLabels(const char *body, const char *end, char (&labels)[5][10])
{
	const char *cursor = telemetryMetadataStart(body, end, false);
	memset(labels, 0, sizeof(labels));
	for (auto &label : labels)
	{
		const char *field;
		size_t len = nextTelemetryField(cursor, end, field);
		if (len >= sizeof(label))
			len = sizeof(label) - 1;
		memcpy(label, field, len);
	}
}

static void parseTelemetryEquations(const char *body, const char *end, float (&coefficients)[15])
{
	const char *cursor = telemetryMetadataStart(body, end, true);
	// Preserve atof conversion while bounding its input by the actual field.
	// A field cannot exceed the packet buffer that contains it.
	char number[sizeof(pbuf_t::data)];
	for (auto &coefficient : coefficients)
	{
		const char *field;
		const size_t len = nextTelemetryField(cursor, end, field);
		memcpy(number, field, len);
		number[len] = '\0';
		coefficient = len ? atof(number) : 0;
	}
}

int ParseAPRS::parse_aprs_telem(struct pbuf_t *pb, const char *body, const char *body_end)
{
	char *p;
	if (memcmp(body, "UNIT.", 5) == 0)
	{
		pb->flags |= F_UNIT;
		parseTelemetryLabels(body, body_end, pb->tlm_unit.val);
	}
	else if (memcmp(body, "PARM.", 5) == 0)
	{
		pb->flags |= F_PARM;
		parseTelemetryLabels(body, body_end, pb->tlm_parm.val);
	}
	else if (memcmp(body, "EQNS.", 5) == 0)
	{
		pb->flags |= F_EQNS;
		parseTelemetryEquations(body, body_end, pb->tlm_eqns.val);
	}
	else if (memcmp(body, "BITS.", 5) == 0)
	{
		uint8_t value = 0;
		if (parseTelemetryBits(body + 5, body_end, value))
		{
			// Bit sense ends at the title separator or the end of the field.
			const char *after = body + 13;
			while (after < body_end && (*after == ' ' || *after == '\r' || *after == '\n'))
				++after;
			if (after == body_end || *after == ',' || *after == '\0')
			{
				pb->telemetry.bitsFlag = value;
				pb->flags |= F_BITS;
			}
		}
	}
	else if (*body == '#')
	{
		pb->flags |= F_TLM;
		pb->telemetry.bits_set = false;
		pb->telemetry.bits = 0;
		p = (char *)body + 1;
		if (body_end - p >= 3 && memcmp(p, "MIC", 3) == 0)
		{
			// MIC replaces the sequence counter; a comma before A1 is optional.
			pb->telemetry.seq = 0;
			p += 3;
			if (p < body_end && *p == ',')
				++p;
		}
		else
		{
			pb->telemetry.seq = atoi(p);
			p = (char *)memchr(p, ',', body_end - p);
			if (!p)
				return 1;
			++p;
		}
		for (int ch = 0; ch < 5 && p < body_end; ++ch)
		{
			pb->telemetry.val[ch] = atof(p);
			p = (char *)memchr(p, ',', body_end - p);
			if (!p)
				return 1;
			++p;
		}
		if (parseTelemetryBits(p, body_end, pb->telemetry.bits))
		{
			pb->telemetry.bits_set = true;
			p += 8;
		}
		// The optional free-form comment starts immediately after the bits.
		if (body_end[-1] == '\0')
			--body_end;
		if (p < body_end)
		{
			pb->comment = p;
			pb->comment_len = body_end - p;
		}
	}

	// log_d("parse_aprs_telem");

	// pbuf_fill_pos(pb, lat, lng, 0, 0);
	return 1; // okay
}

/*
 *	Parse a MIC-E position packet
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 10, page 42 (52 in PDF)
 *
 */

int ParseAPRS::parse_aprs_mice(struct pbuf_t *pb, const unsigned char *body, const unsigned char *body_end)
{
	float lat = 0.0, lng = 0.0;
	unsigned int lat_deg = 0, lat_min = 0, lat_min_frag = 0, lng_deg = 0, lng_min = 0, lng_min_frag = 0;
	const char *d_start;
	char dstcall[7];
	char *p;
	char sym_table, sym_code;
	int posambiguity = 0;
	int i;
	double speed, course_speed, course_speed_tmp, course;

	log_d("parse_aprs_mice: %.*s", pb->packet_len - 2, pb->data);

	/* check packet length */
	if (body_end - body < 8)
		return 0;
	// log_d("-----------------");
	// log_d(pb->srccall_end);
	// log_d(pb->dstcall_end_or_ssid);
	/* check that the destination call exists and is of the right size for mic-e */
	d_start = pb->srccall_end + 1;
	if (pb->dstcall_end_or_ssid - d_start != 6)
	{
		log_d(".. bad destcall length! ");
		return 0; /* eh...? */
	}

	/* validate destination call:
	 * A-K characters are not used in the last 3 characters
	 * and MNO are never used
	 */
	// if (debug)printf(" destcall='%6.6s'",d_start);
	for (i = 0; i < 3; i++)
		if (!((d_start[i] >= '0' && d_start[i] <= '9') || (d_start[i] >= 'A' && d_start[i] <= 'L') || (d_start[i] >= 'P' && d_start[i] <= 'Z')))
		{
			log_d(".. bad destcall characters in posits 1..3");
			return 0;
		}

	for (i = 3; i < 6; i++)
		if (!((d_start[i] >= '0' && d_start[i] <= '9') || (d_start[i] == 'L') || (d_start[i] >= 'P' && d_start[i] <= 'Z')))
		{
			log_d(".. bad destcall characters in posits 4..6");
			return 0;
		}

	log_d("\tpassed dstcall format check");

	/* validate information field (longitude, course, speed and
	 * symbol table and code are checked). Not bullet proof..
	 *
	 *   0          1          23            4          5          6              7
	 * /^[\x26-\xcf][\x26-\x93][\x1c-\x7f]{2}[\x1c-\x7d][\x1c-\x7f][\x21-\x7b\x7d][\/\\A-Z0-9]/
	 *
	 * body[0] upper bound extended to 0xcf: longitude degrees 100-179 encode as d+28=128-207 (0x80-0xcf)
	 * body[1] upper bound extended to 0x93: minutes with +60 bias encode up to 59+28+60=147 (0x93)
	 */
	if (body[0] < 0x26 || body[0] > 0xcf)
	{
		log_d("..bad infofield column 1");
		return 0;
	}
	if (body[1] < 0x26 || body[1] > 0x93)
	{
		log_d("..bad infofield column 2");
		return 0;
	}
	if (body[2] < 0x1c || body[2] > 0x7f)
	{
		log_d("..bad infofield column 3");
		return 0;
	}
	if (body[3] < 0x1c || body[3] > 0x7f)
	{
		log_d("..bad infofield column 4");
		return 0;
	}
	if (body[4] < 0x1c || body[4] > 0x7d)
	{
		log_d("..bad infofield column 5");
		return 0;
	}
	if (body[5] < 0x1c || body[5] > 0x7f)
	{
		log_d("..bad infofield column 6");
		return 0;
	}
	if ((body[6] < 0x21 || body[6] > 0x7b) && body[6] != 0x7d)
	{
		log_d("..bad infofield column 7");
		return 0;
	}
	if (!valid_sym_table_uncompressed(body[7]))
	{
		log_d("..bad symbol table entry on column 8");
		return 0;
	}

	log_d("\tpassed info format check");

	/* make a local copy, we're going to modify it */
	strncpy(dstcall, d_start, 6);
	dstcall[6] = 0;

	/* First do the destination callsign
	 * (latitude, message bits, N/S and W/E indicators and long. offset)
	 *
	 * Translate the characters to get the latitude
	 */

	// fprintf(stderr, "\tuntranslated dstcall: %s\n", dstcall);
	for (p = dstcall; *p; p++)
	{
		if (*p >= 'A' && *p <= 'J')
			*p -= 'A' - '0';
		else if (*p >= 'P' && *p <= 'Y')
			*p -= 'P' - '0';
		else if (*p == 'K' || *p == 'L' || *p == 'Z')
			*p = '_';
	}
	// fprintf(stderr, "\ttranslated dstcall: %s\n", dstcall);

	// position ambiquity is going to get ignored now,
	// it's not needed in this application.

	if (dstcall[5] == '_')
	{
		dstcall[5] = '5';
		posambiguity = 1;
	}
	if (dstcall[4] == '_')
	{
		dstcall[4] = '5';
		posambiguity = 2;
	}
	if (dstcall[3] == '_')
	{
		dstcall[3] = '5';
		posambiguity = 3;
	}
	if (dstcall[2] == '_')
	{
		dstcall[2] = '3';
		posambiguity = 4;
	}
	if (dstcall[1] == '_' || dstcall[0] == '_')
	{
		log_d("..bad pos-ambiguity on destcall");
		return 0;
	} // cannot use posamb here

	// convert to degrees, minutes and decimal degrees,
	//  and then to a float lat

	if (sscanf(dstcall, "%2u%2u%2u",
			   &lat_deg, &lat_min, &lat_min_frag) != 3)
	{
		log_d("\tsscanf failed");
		return 0;
	}
	lat = (float)lat_deg + (float)lat_min / 60.0 + (float)lat_min_frag / 6000.0;

	// check the north/south direction and correct the latitude if necessary
	if (d_start[3] <= 0x4c)
		lat = 0 - lat;

	/* Decode the longitude, the first three bytes of the body
	 * after the data type indicator. First longitude degrees,
	 * remember the longitude offset.
	 */
	lng_deg = body[0] - 28;
	if (d_start[4] >= 0x50)
		lng_deg += 100;
	if (lng_deg >= 180 && lng_deg <= 189)
		lng_deg -= 80;
	else if (lng_deg >= 190 && lng_deg <= 199)
		lng_deg -= 190;

	/* Decode the longitude minutes */
	lng_min = body[1] - 28;
	if (lng_min >= 60)
		lng_min -= 60;

	/* ... and minute decimals */
	lng_min_frag = body[2] - 28;

	/* apply position ambiguity to longitude */
	switch (posambiguity)
	{
	case 0:
		/* use everything */
		lng = (float)lng_deg + (float)lng_min / 60.0 + (float)lng_min_frag / 6000.0;
		break;
	case 1:
		/* ignore last number of lng_min_frag */
		lng = (float)lng_deg + (float)lng_min / 60.0 + (float)(lng_min_frag - lng_min_frag % 10 + 5) / 6000.0;
		break;
	case 2:
		/* ignore lng_min_frag */
		lng = (float)lng_deg + ((float)lng_min + 0.5) / 60.0;
		break;
	case 3:
		/* ignore lng_min_frag and last number of lng_min */
		lng = (float)lng_deg + (float)(lng_min - lng_min % 10 + 5) / 60.0;
		break;
	case 4:
		/* minute is unused -> add 0.5 degrees to longitude */
		lng = (float)lng_deg + 0.5;
		break;
	default:
		log_d(".. posambiguity code BUG!");
		return 0;
	}

	/* check the longitude E/W sign */
	if (d_start[5] >= 0x50)
		lng = 0 - lng;

	/* save the symbol table and code */
	sym_code = body[6];
	sym_table = body[7];

	/* ok, we're done */
	/*
	fprintf(stderr, "\tlat %u %u.%u (%.4f) lng %u %u.%u (%.4f)\n",
		lat_deg, lat_min, lat_min_frag, lat,
		lng_deg, lng_min, lng_min_frag, lng);
	fprintf(stderr, "\tsym '%c' '%c'\n", sym_table, sym_code);
	*/
	/* Now onto speed and course. */
	speed = (body[3] - 28) * 10;
	course_speed = body[4] - 28;
	course_speed_tmp = floor(course_speed / 10);
	speed += course_speed_tmp;
	course_speed -= course_speed_tmp * 10;
	course = 100 * course_speed;
	course += body[5] - 28;

	/* Some adjustment. */
	if (speed >= 800)
	{
		speed -= 800;
	}
	if (course >= 400)
	{
		course -= 400;
	}

	/* Save Speed/Course values. */
	// 	packet->speed = malloc(sizeof(double));
	// 	if ( !packet->speed ) return 0;
	pb->speed = speed * KNOT_TO_KMH;
	if (course >= 0)
	{
		pb->flags |= F_CSRSPD;
		// 		packet->course = malloc(sizeof(unsigned int));
		// 		if ( !packet->course ) return 0;
		pb->course = course;
	}

	return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
}

/*
 *	Parse a compressed APRS position packet
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 9, page 36 (46 in PDF)
 *
 */

int ParseAPRS::parse_aprs_compressed(struct pbuf_t *pb, const char *body, const char *body_end)
{
	char sym_table, sym_code;
	int i;
	int lat1, lat2, lat3, lat4;
	int lng1, lng2, lng3, lng4;
	float lat, lng;

	log_v("parse_aprs_compressed");

	/* A compressed position is always 13 characters long.
	 * Make sure we get at least 13 characters and that they are ok.
	 * Also check the allowed base-91 characters at the same time.
	 */

	if ((body_end - body) < 13)
	{
		log_d("\ttoo short");
		return 0; /* too short. */
	}

	sym_table = body[0]; /* has been validated before entering this function */
	sym_code = body[9];

	/* base-91 check */
	for (i = 1; i <= 8; i++)
	{
		if (body[i] < 0x21 || body[i] > 0x7b)
			return 0;
	}

	// fprintf(stderr, "\tpassed length and format checks, sym %c%c\n", sym_table, sym_code);

	/* decode */
	lat1 = (body[1] - 33);
	lat2 = (body[2] - 33);
	lat3 = (body[3] - 33);
	lat4 = (body[4] - 33);

	lat1 = ((((lat1 * 91) + lat2) * 91) + lat3) * 91 + lat4;

	lng1 = (body[5] - 33);
	lng2 = (body[6] - 33);
	lng3 = (body[7] - 33);
	lng4 = (body[8] - 33);

	/* Get other data. */
	const int c1 = body[10] - '!';
	const int s1 = body[11] - '!';
	const int comptype = body[12] - '!';

	lng1 = ((((lng1 * 91) + lng2) * 91) + lng3) * 91 + lng4;

	/* calculate latitude and longitude */

	lat = 90.0F - ((float)(lat1) / 380926.0F);
	lng = -180.0F + ((float)(lng1) / 190463.0F);

	/* Save symbol table. Table chars (a-j) are converted to numbers 0-9. */
	if (sym_table >= 'a' && sym_table <= 'j')
	{
		sym_table = '0' + (sym_table - 'a');
	}

	pb->pos_resolution = 0.291;

	const bool weather = sym_code == '_' && (pb->packettype & (T_POSITION | T_OBJECT));
	const unsigned int cmnLen = body_end - body - 13;
	bool hasCompressedWind = false;

	pb->gps_fix_status = 0;
	pb->course = 0;
	pb->speed = 0;
	pb->altitude = 0;
	pb->radio_range = 0;
	// A complete csT consists of three Base-91 characters.
	if (c1 >= 0 && c1 <= 90 && s1 >= 0 && s1 <= 90 &&
		comptype >= 0 && comptype <= 90)
	{
		pb->gps_fix_status = (comptype & 0x20) != 0;
		if ((comptype & 0x18) == 0x10)
		{
			// GPGGA source: decode the full Base-91 altitude in meters.
			const int cs = c1 * 91 + s1;
			pb->altitude = pow(1.002, cs) * 0.3048;
			pb->flags |= F_ALT;
		}
		else if (c1 == 90)
		{
			pb->radio_range = 2 * pow(1.08, s1) * MPH_TO_KMH;
		}
		else if (weather)
		{
			hasCompressedWind = true;
		}
		else
		{
			// Vehicle course uses 360 for north and zero for unknown.
			pb->course = c1 ? c1 * 4 : 360;
			pb->speed = (pow(1.08, s1) - 1) * KNOT_TO_KMH;
			pb->flags |= F_CSRSPD;
		}
	}

	if (weather)
	{
		// The WX tail may override altitude and range from csT.
		parse_aprs_wx(pb, body + 13, cmnLen, true);
		pb->packettype |= T_WX;
		if (hasCompressedWind)
		{
			pb->wx_report.wind_dir = c1 * 4;
			pb->wx_report.wind_speed = (pow(1.08, s1) - 1) * KNOT_TO_KMH;
			pb->wx_report.flags |= W_WD | W_WS;
		}
		return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
	}

	// Bouy check
	if (sym_table == '\\' && sym_code == 'N')
	{
		parse_aprs_wave(pb, body + 13, (unsigned int)(body_end - body - 13));
		return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
	}
	if (cmnLen > 0)
		parse_aprs_comment(pb, body + 13, cmnLen);
	return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
}

/*
 *	Parse an uncompressed "normal" APRS packet
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 8, page 32 (42 in PDF)
 *
 */

static unsigned int base91BlockLength(const char *text, unsigned int len);
static void decodeCommentTelemetry(pbuf_t *pb, const char *block, unsigned int block_len);
static bool decimalDigit(char c);
static int decimalField(const char *text, unsigned int len);
static bool unknownThreeDigitField(const char *text);
static unsigned int decodeWaveField(fap_wave_report_t *report, const char *text,
									 unsigned int len, bool fieldRun);

static bool waveFieldStart(const char *text, unsigned int len)
{
	return len >= 2 && *text && strchr("TWZCB", *text) && decimalDigit(text[1]);
}

static bool waveFieldAfterBase91(const char *text, unsigned int len)
{
	const unsigned int block = base91BlockLength(text, len);
	if (!block)
		return false;
	unsigned int start = block;
	while (start < len && text[start] == ' ')
		++start;
	return start < len && decodeWaveField(nullptr, text + start, len - start, start == block);
}

// Weather fields must precede comment telemetry.
static bool hasWeatherGustAndTemperature(const char *text, unsigned int len)
{
	for (unsigned int i = 0; i + 4 < len; ++i)
	{
		if (text[i] == '|' && base91BlockLength(text + i, len - i))
			return false;
		if (text[i] == 'g')
		{
			const char *gust = text + i + 1;
			return text[i + 4] == 't' &&
				(decimalField(gust, 3) >= 0 || unknownThreeDigitField(gust));
		}
	}
	return false;
}

int ParseAPRS::parse_aprs_uncompressed(struct pbuf_t *pb, const char *body, const char *body_end)
{
	char posbuf[20];
	unsigned int lat_deg = 0, lat_min = 0, lat_min_frag = 0, lng_deg = 0, lng_min = 0, lng_min_frag = 0;
	float lat, lng;
	char lat_hemi, lng_hemi;
	char sym_table, sym_code;
	int issouth = 0;
	int iswest = 0;

	log_v("parse_aprs_uncompressed");

	if (body_end - body < 19)
	{
		log_d("\ttoo short");
		return 0;
	}

	/* make a local copy, so we can overwrite it at will. */
	memcpy(posbuf, body, 19);
	posbuf[19] = 0;
	// fprintf(stderr, "\tposbuf: %s\n", posbuf);

	// position ambiquity is going to get ignored now,
	// it's not needed in this application.

	/* lat */
	if (posbuf[2] == ' ')
		posbuf[2] = '3';
	if (posbuf[3] == ' ')
		posbuf[3] = '5';
	if (posbuf[5] == ' ')
		posbuf[5] = '5';
	if (posbuf[6] == ' ')
		posbuf[6] = '5';
	/* lng */
	if (posbuf[12] == ' ')
		posbuf[12] = '3';
	if (posbuf[13] == ' ')
		posbuf[13] = '5';
	if (posbuf[15] == ' ')
		posbuf[15] = '5';
	if (posbuf[16] == ' ')
		posbuf[16] = '5';

	// fprintf(stderr, "\tafter filling amb: %s\n", posbuf);
	/* 3210.70N/13132.15E# */
	if (sscanf(posbuf, "%2u%2u.%2u%c%c%3u%2u.%2u%c%c",
			   &lat_deg, &lat_min, &lat_min_frag, &lat_hemi, &sym_table,
			   &lng_deg, &lng_min, &lng_min_frag, &lng_hemi, &sym_code) != 10)
	{
		log_d("\tsscanf failed posbuf=%s",posbuf);
		return 0;
	}

	if (!valid_sym_table_uncompressed(sym_table))
		sym_table = 0;

	if (lat_hemi == 'S' || lat_hemi == 's')
		issouth = 1;
	else if (lat_hemi != 'N' && lat_hemi != 'n')
		return 0; /* neither north or south? bail out... */

	if (lng_hemi == 'W' || lng_hemi == 'w')
		iswest = 1;
	else if (lng_hemi != 'E' && lng_hemi != 'e')
		return 0; /* neither west or east? bail out ... */

	if (lat_deg > 89 || lng_deg > 179)
		return 0; /* too large values for lat/lng degrees */

	lat = (float)lat_deg + (float)lat_min / 60.0 + (float)lat_min_frag / 6000.0;
	lng = (float)lng_deg + (float)lng_min / 60.0 + (float)lng_min_frag / 6000.0;

	/* Finally apply south/west indicators */
	if (issouth)
		lat = 0.0 - lat;
	if (iswest)
		lng = 0.0 - lng;

	// fprintf(stderr, "\tlat %u %u.%u %c (%.3f) lng %u %u.%u %c (%.3f)\n",
	// 	lat_deg, lat_min, lat_min_frag, (int)lat_hemi, lat,
	// 	lng_deg, lng_min, lng_min_frag, (int)lng_hemi, lng);
	// fprintf(stderr, "\tsym '%c' '%c'\n", sym_table, sym_code);
	const char *rest = body + 19;
	const unsigned int rest_len = body_end - rest;
	if (rest_len == 0)
		return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
	const bool waveSymbol = sym_table == '\\' && sym_code == 'N';
	const bool slashAt3 = rest_len >= 4 && rest[3] == '/';
	// Preserve the position extensions after Base91 unless a wave field follows it.
	const bool wavePrefix = waveSymbol && slashAt3 &&
		((rest[0] == '|' && waveFieldAfterBase91(rest, rest_len)) ||
		 (waveFieldStart(rest, rest_len) && decimalDigit(rest[2])));
	if ((slashAt3 && !wavePrefix) || rest[0] == 'c')
	{
		if (hasWeatherGustAndTemperature(rest, rest_len))
		{
			parse_aprs_wx(pb, rest, rest_len);
			return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
		}
		parse_aprs_comment(pb, body + 19, (unsigned int)(body_end - body - 19));
	}
	else if (waveSymbol)
	{
		parse_aprs_wave(pb, body + 19, (unsigned int)(body_end - body - 19));
		return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
	}
	else
	{
		parse_aprs_comment(pb, body + 19, (unsigned int)(body_end - body - 19));
	}

	return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
}

/*
 *	Parse an APRS object
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 11, page 58 (68 in PDF)
 *
 */

int ParseAPRS::parse_aprs_object(struct pbuf_t *pb, const char *body, const char *body_end)
{
	int i;
	int namelen = -1;

	pb->packettype |= T_OBJECT;

	log_d("parse_aprs_object info=%s",body);

	/* check that the object name ends with either * or _ */
	if (*(body + 9) != '*' && *(body + 9) != '_')
	{
		log_d("\tinvalid object kill character");
		return 0;
	}

	/* check that the timestamp ends with one of the valid timestamp type IDs */
	char tz_end = body[16];
	if (tz_end != 'z' && tz_end != 'h' && tz_end != '/')
	{
		log_d("\tinvalid object timestamp character: '%c'", tz_end);
		return 0;
	}

	/* check object's name - scan for non-printable characters and the last
	 * non-space character
	 */
	for (i = 0; i < 9; i++)
	{
		if (body[i] < 0x20 || body[i] > 0x7e)
		{
			log_d("\tobject name has unprintable characters");
			return 0; // non-printable
		}
		if (body[i] != ' ')
			namelen = i;
	}

	if (namelen < 0)
	{
		log_d("\tobject has empty name");
		return 0;
	}

	pb->srcname = body;
	pb->srcname_len = namelen + 1;

	log_d("object name: '%.*s'\n", pb->srcname_len, pb->srcname);

	/* Forward the location parsing onwards */
	if (valid_sym_table_compressed(body[17]))
		return parse_aprs_compressed(pb, body + 17, body_end);

	if (body[17] >= '0' && body[17] <= '9')
		return parse_aprs_uncompressed(pb, body + 17, body_end);

	log_d("no valid position in object");

	return 0;
}

/*
 *	Parse an APRS item
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 11, page 59 (69 in PDF)
 *
 */

int ParseAPRS::parse_aprs_item(struct pbuf_t *pb, const char *body, const char *body_end)
{
	int i;

	pb->packettype |= T_ITEM;

	log_d("parse_aprs_item");

	/* check item's name - scan for non-printable characters and the
	 * ending character ! or _
	 */
	for (i = 0; i < 9 && body[i] != '!' && body[i] != '_'; i++)
	{
		if (body[i] < 0x20 || body[i] > 0x7e)
		{
			log_d("\titem name has unprintable characters");
			return 0; /* non-printable */
		}
	}

	if (body[i] != '!' && body[i] != '_')
	{
		log_d("\titem name ends with neither ! or _");
		return 0;
	}

	if (i < 3 || i > 9)
	{
		log_d("\titem name has invalid length");
		return 0;
	}

	pb->srcname = body;
	pb->srcname_len = i;

	// fprintf(stderr, "\titem name: '%.*s'\n", pb->srcname_len, pb->srcname);

	/* Forward the location parsing onwards */
	i++;
	if (valid_sym_table_compressed(body[i]))
		return parse_aprs_compressed(pb, body + i, body_end);

	if (body[i] >= '0' && body[i] <= '9')
		return parse_aprs_uncompressed(pb, body + i, body_end);

	// parse_aprs_comment(pb, body + 29, (unsigned int)(body_end - body - 29));
	log_d("\tno valid position in item");

	return 0;
}

#if 0
int parse_aprs_txgate(struct pbuf_t *pb, int look_inside_3rd_party, historydb_t *historydb)
{
	int rc = parse_aprs(pb, look_inside_3rd_party, historydb);

	if (pb->packettype & T_THIRDPARTY) {
	  // Tx-IGate needs to know from RF received frames, if there is
	  // source address that arrived from an Tx-IGate...

	  const char *body;
	  const char *body_end;
	  const char *pos_start;
	  const char *info_start = pb->info_start;
	
	  

	}
	return rc;
}
#endif

/*
 *	Try to parse an APRS packet.
 *	Returns 1 if position was parsed successfully,
 *	0 if parsing failed.
 *
 *	Does also front-end part of the output filter's
 *	packet type classification job.
 *
 * TODO: Recognize TELEM packets in !/=@ packets too!
 *
 *	Return 0 for parse failures, 1 for OK.
 */

static unsigned int commentTextLength(const char *text, unsigned int length)
{
	if (length && text[length - 1] == '\0')
		--length;
	return length;
}

static void setComment(pbuf_t *pb, const char *text, unsigned int length)
{
	pb->comment = length ? const_cast<char *>(text) : NULL;
	pb->comment_len = length;
}

int ParseAPRS::parse_aprs(struct pbuf_t *pb)
{
	char packettype, poschar;
	int paclen;
	int rc;
	const char *body;
	const char *body_end;
	const char *pos_start;
	const char *info_start = pb->info_start;

	int look_inside_3rd_party = 1; // Look there once..

	pb->packettype = T_ALL;
	pb->flags = 0;
	setComment(pb, NULL, 0);

	if (!pb->info_start)
		return 0;

	if (pb->data[0] == 'C' && /* Perhaps CWOP ? */
		pb->data[1] == 'W')
	{
		const char *s = pb->data + 2;
		const char *pe = pb->data + pb->packet_len;
		for (; *s && s < pe; ++s)
		{
			int c = *s;
			if (c < '0' || c > '9')
				break;
		}
		if (*s == '>')
			pb->packettype |= T_CWOP;
	}

	/* the following parsing logic has been translated from Ham::APRS::FAP
	 * Perl module to C
	 */

	// ignore the CRLF in the end of the body
	body_end = pb->data + pb->packet_len;

	do
	{
		// body is right after the packet type character
		body = info_start + 1;

		// length of the info field:
		paclen = body_end - info_start;

		if (paclen < 1)
			return 0; // consumed all, or empty packet

		// Check the first character of the packet and
		// determine the packet type
		packettype = *info_start;
		// Serial.println(packettype);
		//  Exit this loop unless it is 3rd-party frame
		if (packettype != '}')
			break;

		const auto inner = fw::aprs::tnc2Payload(body, body_end - body, false);
		if (!inner.info)
			return 0;
		pb->packettype |= T_THIRDPARTY;
		if (!look_inside_3rd_party)
			return 1;

		--look_inside_3rd_party;
		pb->packettype = 0;

		// Payload parsing (including Mic-E) needs the enclosed header.
		// The caller still owns the unchanged outer TNC2 for routing.
		const char *dst = inner.sourceEnd + 1;
		const char *colon = inner.info - 1;
		const char *comma = static_cast<const char *>(memchr(dst, ',', colon - dst));
		pb->dstcall_end = comma ? comma : colon;
		const char *dash = static_cast<const char *>(memchr(dst, '-', pb->dstcall_end - dst));
		pb->dstcall_end_or_ssid = dash ? dash : pb->dstcall_end;
		pb->srccall_end = inner.sourceEnd;
		pb->info_start = info_start = inner.info;
		pb->dstname = dst;
		pb->dstname_len = pb->dstcall_end - dst;
		continue; // and loop..

	} while (1);

	switch (packettype)
	{
		/* the following are obsolete mic-e types: 0x1c 0x1d
		 * case 0x1c:
		 * case 0x1d:
		 */
	case 0x27: /* ' */
	case 0x60: /* ` */
		/* could be mic-e, minimum body length 9 chars */
		if (paclen >= 9)
		{
			pb->packettype |= T_POSITION;
			rc = parse_aprs_mice(pb, (const unsigned char *)body, (const unsigned char *)body_end);
			int len = (int)(body_end - body - 9);
			if (len > 0)
				parse_aprs_comment(pb, body + 9, (unsigned int)len);
			log_d("MICE\n");
			return rc;
		}
		return 0; // bad

	case '!':
		if (*body == '!')
		{ /* Ultimeter 2000 - "tnc2addr:!!" */
			pb->symbol[0] = '/';
			pb->symbol[1] = '_';
			pb->symbol[2] = 0;
			pb->packettype |= T_WX;
			parse_aprs_wx(pb, body, (unsigned int)(body_end - body));
			return 1; // Known Ultimeter format
		}
	case '=':
	case '/':
	case '@':
		/* check that we won't run over right away */
		if (body_end - body < 10)
			return 0; // bad
		/* Normal or compressed location packet, with or without
		 * timestamp, with or without messaging capability
		 *
		 * ! and / have messaging, / and @ have a prepended timestamp
		 */
		pb->packettype |= T_POSITION;
		if (packettype == '/' || packettype == '@')
		{
			/* With a prepended timestamp, jump over it. */
			body += 7;
		}
		poschar = *body;
		if (valid_sym_table_compressed(poschar))
		{ /* [\/\\A-Za-j] */
			/* compressed position packet */
			rc = 0;
			if (body_end - body >= 13)
			{
				rc = parse_aprs_compressed(pb, body, body_end);
			}
			return rc;
		}
		else if (poschar >= 0x30 && poschar <= 0x39)
		{ /* [0-9] */
			/* normal uncompressed position */
			rc = 0;
			if (body_end - body >= 19)
			{
				rc = parse_aprs_uncompressed(pb, body, body_end);
			}
			return rc;
		}
		return 0;

	case '$':
		pb->symbol[0] = '\\';
		pb->symbol[1] = 's';
		pb->symbol[2] = 0;
		if (body_end - body > 10)
		{
			// Is it OK to declare it as position packet ?
			rc = parse_aprs_nmea(pb, body, body_end);
			parse_aprs_comment(pb, body + 10, (unsigned int)(body_end - body - 10),
							   (pb->packettype & T_POSITION) ? CommentMode::Position : CommentMode::Text);
			return rc;
		}
		return 0;

	case ':':
	{
		const char *message_end = body_end;
		if (message_end > body && message_end[-1] == '\0')
			--message_end;
		if (message_end - body < 10 || body[9] != ':')
			return 0;
		pb->symbol[0] = '/';
		pb->symbol[1] = ']';
		pb->symbol[2] = 0;
		pb->packettype |= T_MESSAGE;
		// quick and loose way to identify NWS and SKYWARN messages
		// they do apparently originate from "WXSRV", but that is not
		// guaranteed thing...
		if (memcmp(body, "NWS-", 4) == 0) // as seen on specification
			pb->packettype |= T_NWS;
		if (memcmp(body, "NWS_", 4) == 0) // as seen on data
			pb->packettype |= T_NWS;
		if (memcmp(body, "SKY", 3) == 0) // as seen on specification
			pb->packettype |= T_NWS;

		// Is it perhaps TELEMETRY related "message" ?
		if (message_end - body >= 15 && body[9] == ':' &&
			(memcmp(body + 9, ":PARM.", 6) == 0 ||
			 memcmp(body + 9, ":UNIT.", 6) == 0 ||
			 memcmp(body + 9, ":EQNS.", 6) == 0 ||
			 memcmp(body + 9, ":BITS.", 6) == 0))
		{
			pb->packettype &= ~T_MESSAGE;
			pb->packettype |= T_TELEMETRY;
			// Fall through to recipient location lookup
			pb->symbol[0] = '/';
			pb->symbol[1] = 't';
			pb->symbol[2] = 0;
			parse_aprs_telem(pb, body + 10, message_end);
		}

		// Or perhaps a DIRECTED QUERY ?
		if (message_end - body > 10 && body[10] == '?')
		{
			pb->packettype &= ~T_MESSAGE;
			pb->packettype |= T_QUERY;
			// Fall through to recipient location lookup
		}

		// Now find out if the message RECIPIENT address is known
		// to have some location data ?  Because then we can treat
		// them the same way in filters as we do those with real
		// positions..
		{
			const char *p;
			int i;
			// #ifndef DISABLE_IGATE
			//			history_cell_t *history;
			// #endif
			pb->dstname = body;
			p = body;
			for (i = 0; i < CALLSIGNLEN_MAX; ++i)
			{
				// the recipient address is space padded
				// to 9 chars, while our historydb is not.
				if (*p == 0 || *p == ' ' || *p == ':')
					break;
				p++;
			}
			// Serial.println(p);
			pb->dstname_len = p - body;
			// #ifndef DISABLE_IGATE
			//                         if (historydb != NULL) {
			//                         	history = historydb_lookup( historydb, pb->dstname, i );
			//                                 if (history != NULL) {
			//					pb->lat     = history->lat;
			//                                         pb->lng     = history->lon;
			//                                         pb->cos_lat = history->coslat;
			//
			//                                         pb->flags  |= F_HASPOS;
			//                                 }
			//                         }
			// #endif
		}
		parse_aprs_message(pb);
		// Messages, definitions and directed queries are literal text,
		// including the recipient. Their pointers refer to the same bytes.
		setComment(pb, body, message_end - body);
		return 1;
	}

	case ';':
		if (body_end - body > 29)
		{
			rc = parse_aprs_object(pb, body, body_end);
			return rc;
		}
		return 0; // too short

	case '>':
		pb->symbol[0] = '/';
		pb->symbol[1] = 'B';
		pb->symbol[2] = 0;
		pb->packettype |= T_STATUS;
		parse_aprs_comment(pb, body, (unsigned int)(body_end - body), CommentMode::Text);
		return 1; // ok

	case '<':
		pb->packettype |= T_STATCAPA;
		return 1; // ok

	case '?':
		pb->symbol[0] = '\\';
		pb->symbol[1] = '?';
		pb->symbol[2] = 0;
		pb->packettype |= T_QUERY;
		setComment(pb, body, commentTextLength(body, body_end - body));
		return 1; // ok at igate/digi

	case ')':
		// Three name characters, a delimiter and 13 compressed position bytes.
		if (body_end - body >= 17)
		{
			rc = parse_aprs_item(pb, body, body_end);
			return rc;
		}
		return 0; // too short

	case 'T':
		pb->symbol[0] = '/';
		pb->symbol[1] = '?';
		pb->symbol[2] = 0;
		if (body_end - body > 18)
		{
			pb->packettype |= T_TELEMETRY;
			rc = parse_aprs_telem(pb, body, body_end);
			// log_d("\n");
			if (!(pb->flags & F_TLM))
				parse_aprs_comment(pb, body, (unsigned int)(body_end - body), CommentMode::Text);
			return rc;
		}
		return 0; // too short

	case '#': /* Peet Bros U-II Weather Station */
	case '*': /* Peet Bros U-I  Weather Station */
	case '_': /* Weather report without position */
		/* symbol table and code */
		pb->symbol[0] = '/';
		pb->symbol[1] = '_';
		pb->symbol[2] = 0;
		// pb->packettype |= T_WX;
		parse_aprs_wx(pb, body, (unsigned int)(body_end - body));
		return 1; // good

	case '{':
		pb->packettype |= T_USERDEF;
		return 1; // okay at digi?

	// the packettype is never '}'
	case '}':
		pb->packettype |= T_THIRDPARTY;
		return 1; // 3rd-party is okay at digi

	default:
		break;
	}

	/* When all else fails, try to look for a !-position that can
	 * occur anywhere within the 40 first characters according
	 * to the spec.  (X1J TNC digipeater bugs...)
	 */
	pos_start = (char *)memchr(body, '!', body_end - body);
	if ((pos_start) && pos_start - body <= 39)
	{
		poschar = *pos_start;
		if (valid_sym_table_compressed(poschar))
		{ /* [\/\\A-Za-j] */
			/* compressed position packet */
			int rc = 0;
			if (body_end - pos_start >= 13)
			{
				rc = parse_aprs_compressed(pb, pos_start, body_end);
				// parse_aprs_comment(pb, body + 19, (unsigned int)(body_end - body - 19));
			}
			return rc;
		}
		else if (poschar >= 0x30 && poschar <= 0x39)
		{ /* [0-9] */
			/* normal uncompressed position */
			int rc = 0;
			if (body_end - pos_start >= 19)
				rc = parse_aprs_uncompressed(pb, pos_start, body_end);
			return rc;
		}
	}

	return 0; // bad
}

// APRS IDs contain 1-5 alphanumeric characters. A reply-ack suffix
// carries a two-character message ID, '}', and optionally two ACK characters.
static int messageIdLength(const char *id, const char *end)
{
	const int length = end - id;
	if (length < 1 || length > 5)
		return 0;
	int idLength = length;
	for (int n = 0; n < length; ++n)
	{
		const char c = id[n];
		if ((c >= '0' && c <= '9') ||
			(c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
			continue;
		if (c != '}' || n != 2 || (length != 3 && length != 5))
			return 0;
		idLength = 2;
	}
	return idLength;
}

int ParseAPRS::parse_aprs_message(struct pbuf_t *pb)
{
	aprs_message_t *am = &pb->msg;
	memset(am, 0, sizeof(*am));

	if (!(pb->packettype & T_MESSAGE))
		return -1;

	const char *end = pb->data + pb->packet_len;
	if (end - pb->info_start < 11 || pb->info_start[10] != ':')
		return -2;

	am->body = pb->info_start + 11;
	if (end > am->body && end[-1] == '\0')
		--end;
	if (end > am->body && end[-1] == '\n')
		--end;
	if (end > am->body && end[-1] == '\r')
		--end;
	am->body_len = end - am->body;

	// ACK and REJ carry only an ID. A valid acknowledgement cannot
	// contain a message ID delimiter, so check it before scanning the suffix.
	if (am->body_len >= 4 && am->body_len <= 8)
	{
		const char *body = am->body;
		const bool ack = body[0] == 'a' && body[1] == 'c' && body[2] == 'k';
		const bool rej = body[0] == 'r' && body[1] == 'e' && body[2] == 'j';
		if (ack || rej)
		{
			const char *id = body + 3;
			const int length = messageIdLength(id, end);
			if (length)
			{
				am->is_ack = ack;
				am->is_rej = rej;
				am->msgid = id;
				am->msgid_len = length;
				am->body_len = 0;
				return 0;
			}
		}
	}

	// The longest legal ID suffix has five characters after the delimiter.
	const int searchLength = am->body_len < 6 ? am->body_len : 6;
	const char *suffix = end - searchLength;
	for (const char *p = end; p > suffix;)
	{
		if (*--p != '{')
			continue;
		const int length = messageIdLength(p + 1, end);
		if (length)
		{
			am->msgid = p + 1;
			am->msgid_len = length;
			am->body_len = p - am->body;
		}
		break;
	}
	return 0;
}

char *ParseAPRS::parse_remove_part(char const *input, unsigned int const input_len, unsigned int const part_so, unsigned int const part_eo, unsigned int *result_len)
{
	if (!input || !input_len || part_so >= input_len || part_eo > input_len || part_so >= part_eo)
	{
		*result_len = 0;
		return NULL;
	}

	char *result = const_cast<char *>(input);
	*result_len = input_len - (part_eo - part_so);
	memmove(result + part_so, input + part_eo, input_len - part_eo);
	result[*result_len] = '\0';
	return *result_len ? result : NULL;
}

// Return the length of a recognized wave field. A null report only validates the field.
static unsigned int decodeWaveField(fap_wave_report_t *report, const char *text,
									 unsigned int len, bool fieldRun)
{
	unsigned int flag, maxDigits, attachedDigits;
	double fap_wave_report_t::*value;
	switch (*text)
	{
	case 'T':
		flag = O_TEMP;
		maxDigits = attachedDigits = 4;
		value = &fap_wave_report_t::Temp;
		break;
	case 'W':
		flag = O_HS;
		maxDigits = 4;
		attachedDigits = 3;
		value = &fap_wave_report_t::Hs;
		break;
	case 'Z':
		flag = O_TZ;
		maxDigits = 3;
		attachedDigits = 2;
		value = &fap_wave_report_t::Tz;
		break;
	case 'C':
		flag = O_TC;
		maxDigits = 3;
		attachedDigits = 2;
		value = &fap_wave_report_t::Tc;
		break;
	case 'B':
		flag = O_BAT;
		maxDigits = attachedDigits = 3;
		value = &fap_wave_report_t::Bat;
		break;
	default:
		return 0;
	}
	if (report && (report->flags & flag))
		return 0;

	// Keep the decimal widths supported by the original field buffers.
	unsigned int length = 1;
	while (length < len && decimalDigit(text[length]))
	{
		if (length > maxDigits)
			return 0;
		++length;
	}
	if (length == 1)
		return 0;

	// Short fields must end at a word boundary or another numeric field.
	// A full-width field in the wave sequence can have an attached comment.
	if (length < len && isalnum(static_cast<unsigned char>(text[length])))
	{
		const bool nextField = waveFieldStart(text + length, len - length);
		if (!nextField && !(fieldRun && length - 1 >= attachedDigits))
			return 0;
	}
	if (report)
	{
		const int decoded = decimalField(text + 1, length - 1);
		report->*value = (flag & (O_TEMP | O_BAT)) ? decoded / 100.0 : decoded;
		report->flags |= flag;
	}
	return length;
}

int ParseAPRS::parse_aprs_wave(struct pbuf_t *pb, char const *input, unsigned int const input_len)
{
	if (!pb || !input || !input_len)
		return 0;
	pb->wave_report = {};
	char *rest = const_cast<char *>(input);
	const unsigned int rest_len = commentTextLength(input, input_len);
	unsigned int read = 0, written = 0;
	bool fieldRun = true;
	while (read < rest_len)
	{
		// Decode the first telemetry block in the original span. Removing a
		// wave field can join unrelated pipes into a synthetic block.
		const unsigned int block = rest[read] == '|' ? base91BlockLength(rest + read, rest_len - read) : 0;
		if (block)
		{
			if (!(pb->flags & F_B91TLM))
				decodeCommentTelemetry(pb, rest + read, block);
			else
			{
				if (written != read)
					memmove(rest + written, rest + read, block);
				written += block;
			}
			read += block;
			fieldRun = true;
			continue;
		}
		if (fieldRun || !isalnum(static_cast<unsigned char>(rest[written - 1])))
		{
			const unsigned int field = decodeWaveField(&pb->wave_report, rest + read, rest_len - read, fieldRun);
			if (field)
			{
				read += field;
				fieldRun = true;
				continue;
			}
		}
		rest[written++] = rest[read++];
		fieldRun = false;
	}
	if (written < rest_len)
		rest[written] = '\0';
	if (rest_len >= 3 || pb->wave_report.flags)
		pb->packettype |= T_WAVE;
	setComment(pb, rest, written);
	return 1;
}

// Missing measurements have a valid field width but no numeric value.
static constexpr int missingWeatherValue = -100000;

static bool readWeatherValue(const char *text, unsigned int len, unsigned int width,
                             bool allowNegative, int &value)
{
	if (len < width)
		return false;
	if (width == 3 && unknownThreeDigitField(text))
	{
		value = missingWeatherValue;
		return true;
	}
	if (text[0] == '.' || text[0] == ' ')
	{
		for (unsigned int i = 1; i < width; ++i)
			if (text[i] != text[0])
				return false;
		value = missingWeatherValue;
		return true;
	}
	const bool negative = allowNegative && text[0] == '-';
	const int number = decimalField(text + negative, width - negative);
	if (number < 0)
		return false;
	value = negative ? -number : number;
	return true;
}

// Most wire fields have their own report flag. Reserve the remaining bits
// for alternate encodings and retained fields so every tag is tracked separately.
enum : uint32_t
{
	SeenPreciseTemp = 1u << 22,
	SeenPreciseHumidity = 1u << 23,
	SeenHighLuminosity = 1u << 24,
	SeenHighCO2 = 1u << 25,
	SeenLegacyPM25 = 1u << 26,
	SeenLegacyPM100 = 1u << 27,
	SeenSound = 1u << 28,
	SeenBatteryVoltage = 1u << 29,
	SeenBatteryCurrent = 1u << 30,
	SeenSolarVoltage = 1u << 31,
};

struct WeatherFieldFormat
{
	uint32_t seenBit;
	unsigned int width;
};

// The width excludes the field tag. W and o have both local and legacy forms.
static WeatherFieldFormat weatherFieldFormat(const char *text, unsigned int len)
{
	switch (text[0])
	{
	case 'c': return {W_WD, 3};
	case 's': return {W_WS, 3};
	case 'g': return {W_WG, 3};
	case 't': return {W_TEMP, 3};
	case 'T': return {SeenPreciseTemp,
		len >= 6 && text[1] == '-' && decimalDigit(text[5]) ? 5u : 4u};
	case 'r': return {W_R1H, 3};
	case 'p': return {W_R24H, 3};
	case 'P': return {W_RMN, 3};
	case 'h': return {W_HUM, 2};
	case 'H': return {SeenPreciseHumidity, 3};
	case 'b': return {W_BAR, 5};
	case 'L': return {W_PAR, 3};
	case 'l': return {SeenHighLuminosity, 3};
	case 'S': return {W_SNOW, 3};
	case 'm': return {W_SOIL_TEMP, 3};
	case 'M': return {W_SOIL_HUM, 3};
	case 'w': return {W_WATER_TEMP, 3};
	case 'W': case 'o':
	{
		const bool fourDigits = len >= 5 && (decimalDigit(text[4]) ||
			((text[1] == '.' || text[1] == ' ') && text[4] == text[1]));
		const uint32_t bit = text[0] == 'W' ? W_WATER_TDS :
			(fourDigits ? W_TVOC : SeenLegacyPM25);
		return {bit, fourDigits ? 4u : 3u};
	}
	case 'v': return {W_WATER_LVL, 3};
	case 'd': return {W_PM25, 3};
	case 'D': return {W_PM100, 3};
	case 'O': return {SeenLegacyPM100, 3};
	case 'x': return {W_CO2, 4};
	case 'X': return {SeenHighCO2, 4};
	case 'F': return {W_CH2O, 4};
	case 'u': return {W_UV, 2};
	case 'n': return {SeenSound, 3};
	case 'B': return {SeenBatteryVoltage, 4};
	case 'I': return {SeenBatteryCurrent, len >= 2 && text[1] == '-' ? 5u : 4u};
	case 'V': return {SeenSolarVoltage, 4};
	default: return {};
	}
}

int ParseAPRS::parse_aprs_wx(struct pbuf_t *pb, char const *input, unsigned int const input_len, bool compressedPosition)
{
	if (!pb)
		return 0;
	pb->wx_report = {};
	setComment(pb, NULL, 0);
	if (!input || !input_len)
		return 0;

	pb->packettype |= T_WX;
	auto &wx = pb->wx_report;
	char *rest = const_cast<char *>(input);
	const unsigned int rest_len = strnlen(input, input_len);
	unsigned int read = 0, written = 0;
	// A compressed position carries wind in csT; preserve wind-like suffixes.
	uint32_t seenFields = compressedPosition ? W_WD | W_WS : 0;
	bool preciseTemperature = false, preciseHumidity = false;
	bool highLuminosity = false, highCO2 = false;

	// Located weather starts with a fixed-width direction/speed pair.
	int direction, speed;
	if (!compressedPosition && rest_len >= 7 && input[3] == '/' &&
		readWeatherValue(input, 3, 3, false, direction) &&
		readWeatherValue(input + 4, 3, 3, false, speed))
	{
		if (direction != missingWeatherValue)
		{
			wx.wind_dir = direction;
			wx.flags |= W_WD;
		}
		if (speed != missingWeatherValue)
		{
			wx.wind_speed = speed * MPH_TO_KMH;
			wx.flags |= W_WS;
		}
		seenFields = W_WD | W_WS;
		read = 7;
	}
	else if (rest_len >= 8 && decimalField(input, 8) >= 0 &&
			pb->info_start && *pb->info_start == '_')
	{
		// Keep the positionless MDHM timestamp in the comment as before.
		read = written = 8;
	}

	while (read < rest_len)
	{
		const char *field = rest + read;
		const char tag = *field;
		const WeatherFieldFormat format = weatherFieldFormat(field, rest_len - read);
		const unsigned int width = format.width;
		const bool signedValue = tag == 't' || tag == 'T' || tag == 'm' || tag == 'w' || tag == 'I';
		int value;
		if (!width || (seenFields & format.seenBit) ||
			!readWeatherValue(field + 1, rest_len - read - 1, width, signedValue, value))
			break;
		// An otherwise valid repeated field starts the comment. Missing values
		// occupy the same wire field without setting a measurement flag.
		seenFields |= format.seenBit;

		// These local extensions have no WX report member. Keep their bytes
		// but allow the high-precision measurements following them to decode.
		if (tag == 'n' || tag == 'B' || tag == 'I' || tag == 'V')
		{
			if (written != read)
				memmove(rest + written, field, width + 1);
			written += width + 1;
		}
		else if (value != missingWeatherValue)
		{
			switch (tag)
			{
			case 'c':
				wx.wind_dir = value;
				wx.flags |= W_WD;
				break;
			case 's':
				wx.wind_speed = value * MPH_TO_KMH;
				wx.flags |= W_WS;
				break;
			case 'g':
				wx.wind_gust = value * MPH_TO_KMH;
				wx.flags |= W_WG;
				break;
			case 't':
				if (!preciseTemperature)
				{
					wx.temp = FAHRENHEIT_TO_CELCIUS(value);
					wx.flags |= W_TEMP;
				}
				break;
			case 'T':
				wx.temp = FAHRENHEIT_TO_CELCIUS(value / 50.0);
				wx.flags |= W_TEMP;
				preciseTemperature = true;
				break;
			case 'r':
				wx.rain_1h = value * HINCH_TO_MM;
				wx.flags |= W_R1H;
				break;
			case 'p':
				wx.rain_24h = value * HINCH_TO_MM;
				wx.flags |= W_R24H;
				break;
			case 'P':
				wx.rain_midnight = value * HINCH_TO_MM;
				wx.flags |= W_RMN;
				break;
			case 'h':
				if (!preciseHumidity)
				{
					wx.humidity = value ? value : 100;
					wx.flags |= W_HUM;
				}
				break;
			case 'H':
				wx.humidity = value / 10.0;
				wx.flags |= W_HUM;
				preciseHumidity = true;
				break;
			case 'b':
				wx.pressure = value / 10.0;
				wx.flags |= W_BAR;
				log_v("Barometric: %05d\n", value);
				break;
			case 'L': case 'l':
				if (!highLuminosity || tag == 'l')
				{
					highLuminosity = tag == 'l';
					wx.luminosity = value + (highLuminosity ? 1000 : 0);
					wx.flags |= W_PAR;
				}
				break;
			case 'S':
				wx.snow = value;
				wx.flags |= W_SNOW;
				break;
			case 'm':
				wx.soil_temp = FAHRENHEIT_TO_CELCIUS(value);
				wx.flags |= W_SOIL_TEMP;
				break;
			case 'M':
				wx.soil_moisture = value / 10.0F;
				wx.flags |= W_SOIL_HUM;
				break;
			case 'w':
				wx.water_temp = FAHRENHEIT_TO_CELCIUS(value);
				wx.flags |= W_WATER_TEMP;
				break;
			case 'W':
				wx.water_tds = value;
				wx.flags |= W_WATER_TDS;
				break;
			case 'v':
				wx.water_level = value;
				wx.flags |= W_WATER_LVL;
				break;
			case 'o':
				if (width == 4)
				{
					wx.tvoc = value;
					wx.flags |= W_TVOC;
					break;
				}
				// Legacy three-digit o is PM2.5.
				[[fallthrough]];
			case 'd':
				wx.pm25 = value;
				wx.flags |= W_PM25;
				break;
			case 'D': case 'O':
				wx.pm100 = value;
				wx.flags |= W_PM100;
				break;
			case 'x': case 'X':
				if (!highCO2 || tag == 'X')
				{
					highCO2 = tag == 'X';
					wx.co2 = value * (highCO2 ? 10 : 1);
					wx.flags |= W_CO2;
				}
				break;
			case 'F':
				wx.ch2o = value;
				wx.flags |= W_CH2O;
				break;
			case 'u':
				wx.uv = value;
				wx.flags |= W_UV;
				break;
			}
		}
		read += width + 1;
	}
	if (wx.flags & W_HUM)
	{
		if (preciseHumidity)
			log_v("Humidity2: %0.1f\n", wx.humidity);
		else
			log_v("Humidity: %0.1f\n", wx.humidity);
	}

	// Decode the original comment suffix before joining it to any preserved
	// fields. Only compressed weather also carries position extensions here.
	const unsigned int suffix_len = compressedPosition
		? parse_aprs_comment(pb, rest + read, rest_len - read, CommentMode::CompressedWeather)
		: parse_aprs_comment_telemetry(pb, rest + read, rest_len - read);
	if (written != read && suffix_len)
		memmove(rest + written, rest + read, suffix_len);
	written += suffix_len;
	if (written < input_len)
		rest[written] = '\0';
	setComment(pb, rest, written);
	return 1;
}

/*
 *	Decode one 2-character APRS base-91 value ("!!" .. "{{"), 0 .. 8280.
 *	APRS uses its own base-91 definition, not the internet standard one.
 */
static int aprsBase91Pair(const char *p)
{
	return ((p[0] - 33) * 91) + (p[1] - 33);
}

/*
 * Length of a Base-91 comment telemetry block beginning with a pipe.
 * The payload contains 2 to 7 pairs of printable Base-91 characters.
 */
static unsigned int base91BlockLength(const char *text, unsigned int len)
{
	for (unsigned int i = 1; i < len && i <= 15; ++i)
	{
		const char c = text[i];
		if (c == '|')
			return i >= 5 && (i & 1) ? i + 1 : 0;
		if (c < '!' || c > '{')
			break;
	}
	return 0;
}

static void decodeCommentTelemetry(pbuf_t *pb, const char *block, unsigned int block_len)
{
	const char *p = block + 1;
	const int fields = (int)((block_len - 2) / 2);
	pb->telemetry.seq = (unsigned int)aprsBase91Pair(p);
	pb->b91_ch = 0;
	for (int i = 0; i < 5 && (i + 1) < fields; i++)
	{
		pb->telemetry.val[i] = (float)aprsBase91Pair(p + 2 + (i * 2));
		pb->b91_ch = (uint8_t)(i + 1);
	}
	if (fields >= 7)
	{
		pb->telemetry.bits = (uint8_t)aprsBase91Pair(p + 12);
		pb->telemetry.bits_set = true;
		pb->b91_bits = true;
	}
	pb->flags |= F_B91TLM;
	log_v("Base-91 telemetry: seq=%u, %u channel(s)%s", pb->telemetry.seq, (unsigned)pb->b91_ch,
		  pb->b91_bits ? ", bits" : "");
}

/*
 * Extract the first Base-91 telemetry block from a comment.
 * WX and wave callers can pass a buffer length longer than the text.
 */
unsigned int ParseAPRS::parse_aprs_comment_telemetry(struct pbuf_t *pb, char *comment, unsigned int comment_len)
{
	if (pb == NULL || comment == NULL || comment_len == 0)
		return comment_len;

	const unsigned int text_len = strnlen(comment, comment_len);
	for (unsigned int i = 0; i + 6 <= text_len; ++i)
	{
		if (comment[i] != '|')
			continue;
		const unsigned int block_len = base91BlockLength(comment + i, text_len - i);
		if (!block_len)
			continue;
		decodeCommentTelemetry(pb, comment + i, block_len);
		unsigned int rest_len;
		parse_remove_part(comment, text_len, i, i + block_len, &rest_len);
		return rest_len;
	}
	return comment_len;
}

static bool decimalDigit(char c)
{
	return c >= '0' && c <= '9';
}

// Read a fixed-width decimal field without looking beyond its span.
static int decimalField(const char *text, unsigned int len)
{
	int value = 0;
	for (unsigned int i = 0; i < len; ++i)
	{
		if (!decimalDigit(text[i]))
			return -1;
		value = value * 10 + text[i] - '0';
	}
	return value;
}

static bool unknownThreeDigitField(const char *text)
{
	return !memcmp(text, "...", 3) || !memcmp(text, "   ", 3) || !memcmp(text, "VVV", 3);
}

int ParseAPRS::parse_aprs_comment(struct pbuf_t *pb, char const *input, unsigned int const input_len, CommentMode mode)
{
	unsigned int rest_len = commentTextLength(input, input_len);
	char *rest = const_cast<char *>(input);

	if (mode == CommentMode::Text)
	{
		rest_len = parse_aprs_comment_telemetry(pb, rest, rest_len);
		setComment(pb, rest, rest_len);
		return rest_len;
	}

	// Course and speed are extensions only at the start of the comment.
	if (mode == CommentMode::Position && rest_len >= 7 && rest[3] == '/')
	{
		const int course = decimalField(rest, 3);
		const int speed = decimalField(rest + 4, 3);
		if (((course >= 0 && course <= 360) || unknownThreeDigitField(rest)) &&
			(speed >= 0 || unknownThreeDigitField(rest + 4)))
		{
			pb->flags |= F_CSRSPD;
			if (!pb->course && course >= 1)
				pb->course = course;
			if (!pb->speed && speed >= 0)
				pb->speed = speed * KNOT_TO_KMH;
			parse_remove_part(rest, rest_len, 0, 7, &rest_len);
		}
	}

	// Recognize fields in the current text before moving bytes. A valid
	// Base-91 block may itself contain other extension markers.
	const char *phg = NULL, *rng = NULL, *altitude = NULL, *block = NULL;
	unsigned int block_len = 0;
	for (unsigned int i = 0; i < rest_len; ++i)
	{
		const char *p = rest + i;
		const unsigned int remaining = rest_len - i;
		switch (*p)
		{
		case '|':
		{
			const unsigned int len = base91BlockLength(p, remaining);
			if (len)
			{
				if (!block)
				{
					block = p;
					block_len = len;
				}
				i += len - 1;
			}
			break;
		}
		case 'P':
			if (!phg && remaining >= 7 && !memcmp(p, "PHG", 3) &&
				decimalDigit(p[3]) && p[4] >= '0' && p[4] <= '~' &&
				decimalDigit(p[5]) && decimalDigit(p[6]) &&
				(p[4] != '|' || !base91BlockLength(p + 4, remaining - 4)))
				phg = p;
			break;
		case 'R':
			if (!rng && !phg && remaining >= 7 && !memcmp(p, "RNG", 3) && decimalField(p + 3, 4) >= 0)
				rng = p;
			break;
		case '/':
			if (!altitude && remaining >= 9 && !memcmp(p, "/A=", 3) &&
				(p[3] == '-' ? decimalField(p + 4, 5) : decimalField(p + 3, 6)) >= 0)
				altitude = p;
			break;
		}
	}

	// Preserve the historical preference for PHG over RNG, including
	// complete fields found after free-form text.
	if (phg)
	{
		pb->flags |= F_PHG;
		memcpy(pb->phg, phg + 3, 4);
		pb->phg[4] = 0;
	}
	else if (rng)
	{
		pb->flags |= F_RNG;
		pb->radio_range = decimalField(rng + 3, 4) * MPH_TO_KMH;
	}
	if (altitude)
	{
		const int feet = altitude[3] == '-' ? -decimalField(altitude + 4, 5) : decimalField(altitude + 3, 6);
		pb->altitude = feet * FT_TO_M;
		pb->flags |= F_ALT;
	}
	if (block)
		decodeCommentTelemetry(pb, block, block_len);

	// Remove from the end towards the beginning, keeping earlier offsets
	// valid and never recognizing a new extension across a removed field.
	const char *radio = phg ? phg : rng;
	while (radio || altitude || block)
	{
		const char *last = radio;
		unsigned int length = 7;
		if (altitude && (!last || altitude > last))
		{
			last = altitude;
			length = 9;
		}
		if (block && (!last || block > last))
		{
			last = block;
			length = block_len;
		}
		const unsigned int offset = last - rest;
		parse_remove_part(rest, rest_len, offset, offset + length, &rest_len);
		if (last == radio)
			radio = NULL;
		else if (last == altitude)
			altitude = NULL;
		else
			block = NULL;
	}

	setComment(pb, rest, rest_len);
	return rest_len;
}

uint8_t ParseAPRS::pkgType(const char *raw)
{
	uint8_t type = 0;
	char packettype = 0;
	const char *info_start, *body;
	int paclen = strlen(raw);
	info_start = (char *)strchr(raw, ':');
	if (info_start == NULL)
		return 0;
	packettype = *(info_start + 1);
	body = info_start + 2;

	switch (packettype)
	{
	case '=':
	case '/':
	case '@':
		if (strchr(body, 'r') != NULL)
		{
			if (strchr(body, 'g') != NULL)
			{
				if (strchr(body, 't') != NULL)
				{
					if (strchr(body, 'P') != NULL)
					{
						type = PKG_WX;
					}
				}
			}
		}
		break;
	case ':':
		type = PKG_MESSAGE;
		if (body[9] == ':' &&
			(memcmp(body + 9, ":PARM.", 6) == 0 ||
			 memcmp(body + 9, ":UNIT.", 6) == 0 ||
			 memcmp(body + 9, ":EQNS.", 6) == 0 ||
			 memcmp(body + 9, ":BITS.", 6) == 0))
		{
			type = PKG_TELEMETRY;
		}
		break;
	case '>':
		type = PKG_STATUS;
		break;
	case '?':
		type = PKG_QUERY;
		break;
	case ';':
		type = PKG_OBJECT;
		break;
	case ')':
		type = PKG_ITEM;
		break;
	case 'T':
		type = PKG_TELEMETRY;
		break;
	case '#': /* Peet Bros U-II Weather Station */
	case '*': /* Peet Bros U-I  Weather Station */
	case '_': /* Weather report without position */
		type = PKG_WX;
		break;
	default:
		type = 0;
		break;
	}
	return type;
}

uint16_t ParseAPRS::passCode(char *theCall)
{
	char rootCall[10]; // need to copy call to remove ssid from parse
	char *p1 = rootCall;

	while ((*theCall != '-') && (*theCall != 0))
		*p1++ = toupper(*theCall++);
	*p1 = 0;

	short hash = 0x73e2; // Initialize with the key value
	short i = 0;
	short len = strlen(rootCall);
	char *ptr = rootCall;

	while (i < len)
	{						   // Loop through the string two bytes at a time
		hash ^= (*ptr++) << 8; // xor high byte with accumulated hash
		hash ^= (*ptr++);	   // xor low byte with accumulated hash
		i += 2;
	}
	return hash & 0x7fff; // mask off the high bit so number is always positiv
}
