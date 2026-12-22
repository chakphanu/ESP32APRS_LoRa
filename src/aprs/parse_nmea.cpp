#include "parse_internal.h"
#include <math.h>

namespace fw::aprs {

/*
 *	Parse symbol from destination callsign
 */
static int get_symbol_from_dstcall_twochar(const char c1, const char c2, char *sym_table, char *sym_code)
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

static int get_symbol_from_dstcall(pbuf_t *pb, char *sym_table, char *sym_code)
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

// Step over one part of a sentence and stay at the end of a short one.
static const char *skipField(const char *p, const char *end)
{
	while (p < end && *p != ',')
		++p;
	return p;
}

static const char *skipComma(const char *p, const char *end)
{
	return p < end && *p == ',' ? p + 1 : p;
}

static const char *skipLetter(const char *p, const char *end)
{
	return p < end && *p != ',' ? p + 1 : p;
}

/*
 *	Parse NMEA position packets.
 */

int parse_aprs_nmea(pbuf_t *pb, const char *body, const char *body_end)
{
	float lat, lng;
	const char *latp, *lngp;
	int i, la, lo;
	char lac, loc;
	// Used when the destination does not name a symbol.
	char sym_table = pb->symbol[0], sym_code = pb->symbol[1];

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
		latp = skipField(latp, body_end); // scan over the timestamp
		latp = skipComma(latp, body_end); // .. and into latitude.
		lngp = latp;
		lngp = skipField(lngp, body_end);
		lngp = skipComma(lngp, body_end);
		lngp = skipLetter(lngp, body_end);
		lngp = skipComma(lngp, body_end);

		/* latp, and lngp  point to start of latitude and longitude substrings
		// respectively.
		*/
	}
	else if (memcmp(body, "GPGLL,", 6) == 0)
	{
		/* $GPGLL,xxmm.dddd,<N|S>,yyymm.dddd,<E|W>,hhmmss.dd,S,M*hh<CR><LF>  */
		latp = body + 6; // over the keyword
		lngp = latp;
		lngp = skipField(lngp, body_end); // over latitude
		lngp = skipComma(lngp, body_end); // and lat designator
		lngp = skipLetter(lngp, body_end); // and lat designator
		lngp = skipComma(lngp, body_end);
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
		latp = skipField(latp, body_end); // scan over the timestamp
		latp = skipComma(latp, body_end); // .. and into VALIDITY
		if (*latp != 'A' && *latp != 'V')
			return 0; // INVALID !
		latp = skipLetter(latp, body_end);
		latp = skipComma(latp, body_end);

		/* now it points to latitude substring */
		lngp = latp;
		lngp = skipField(lngp, body_end);

		lngp = skipComma(lngp, body_end);
		lngp = skipLetter(lngp, body_end);
		lngp = skipComma(lngp, body_end);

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
			return refuse(pb, "PNTS sentence too short");
		}
		latp = body + 7; /* Over the keyword */
		/* Accept any registered information code */
		if (*latp++ == ',')
			return 0;
		if (*latp++ != ',')
			return 0;
		/* Scan over date+time info */
		latp = skipField(latp, body_end);
		latp = skipComma(latp, body_end);
		latp = skipField(latp, body_end);
		latp = skipComma(latp, body_end);
		latp = skipField(latp, body_end);
		latp = skipComma(latp, body_end);
		latp = skipField(latp, body_end);
		latp = skipComma(latp, body_end);
		/* now it points to latitude substring */
		lngp = latp;
		lngp = skipField(lngp, body_end);

		lngp = skipComma(lngp, body_end);
		lngp = skipLetter(lngp, body_end);
		lngp = skipComma(lngp, body_end);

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

	if (!(lat < 60 && lng < 60))
		lat = NAN; // Also for minutes that are not a number.
	lat = (float)la + lat / 60.0;
	lng = (float)lo + lng / 60.0;

	if (lac == 'S' || lac == 's')
		lat = -lat;
	if (loc == 'W' || loc == 'w')
		lng = -lng;

	pb->packettype |= T_POSITION;

	// Parse symbol from destination callsign
	get_symbol_from_dstcall(pb, &sym_table, &sym_code);

	return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
}

} // namespace fw::aprs
