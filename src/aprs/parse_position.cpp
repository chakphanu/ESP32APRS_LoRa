#include "parse_internal.h"
#include <initializer_list>
#include <math.h>

namespace fw::aprs {

// Degrees and hundredths of a minute. With ambiguity the last digits count for
// nothing, and every point of the area is as good. Take the middle.
float positionDegrees(unsigned degrees, unsigned hundredths, unsigned ambiguity)
{
	static const unsigned short areas[] = {1, 10, 100, 1000, 6000};
	if (hundredths >= 6000)
		return NAN;
	const unsigned area = areas[ambiguity];
	return degrees + (hundredths - hundredths % area + area / 2) / 6000.0;
}

// Report the symbol and a possible position. An impossible one drops the
// position and keeps the packet. The null position means that the station does
// not know it (APRS101 page 25). Latitude ends at 90 and longitude at 180
// degrees, both included (page 23).
int pbuf_fill_pos(pbuf_t *pb, const float lat, const float lng, const char sym_table, const char sym_code)
{
	pb->symbol[0] = sym_table;
	pb->symbol[1] = sym_code;
	pb->symbol[2] = 0;

	const bool null = fabsf(lat) <= 0.0001F && fabsf(lng) <= 0.0001F;
	// Not a number fails here too.
	if (!null && fabsf(lat) <= 90 && fabsf(lng) <= 180)
	{
		pb->lat = lat;
		pb->lng = lng;
		pb->flags |= F_HASPOS;
	}
	return 1;
}

/*
 *	Parse a compressed APRS position packet
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 9, page 36 (46 in PDF)
 *
 */

int parse_aprs_compressed(pbuf_t *pb, const char *body, const char *body_end)
{
	char sym_table, sym_code;
	int i;
	int lat1, lat2, lat3, lat4;
	int lng1, lng2, lng3, lng4;
	float lat, lng;

	/* A compressed position is always 13 characters long.
	 * Make sure we get at least 13 characters and that they are ok.
	 * Also check the allowed base-91 characters at the same time.
	 */

	if ((body_end - body) < 13)
	{
		return refuse(pb, "compressed position too short");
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

	const bool weather = sym_code == '_';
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
			pb->flags |= F_RNG;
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
		parse_aprs_wx(pb, body + 13, cmnLen, WeatherForm::CompressedPosition);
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
		parse_aprs_comment(pb, body + 13, cmnLen, CommentMode::NoExtension);
	return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
}

/*
 *	Parse an uncompressed "normal" APRS packet
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 8, page 32 (42 in PDF)
 *
 */

int parse_aprs_uncompressed(pbuf_t *pb, const char *body, const char *body_end)
{
	char posbuf[20];
	unsigned int lat_deg = 0, lat_min = 0, lat_min_frag = 0, lng_deg = 0, lng_min = 0, lng_min_frag = 0;
	float lat, lng;
	char lat_hemi, lng_hemi;
	char sym_table, sym_code;
	int issouth = 0;
	int iswest = 0;

	if (body_end - body < 19)
	{
		return refuse(pb, "position too short");
	}

	/* make a local copy, so we can overwrite it at will. */
	memcpy(posbuf, body, 19);
	posbuf[19] = 0;

	// Blanks replace the last digits of the minutes. The level of the latitude
	// applies to the longitude as well (page 24).
	unsigned ambiguity = 0;
	for (char *minutes : {posbuf + 2, posbuf + 12})
	{
		static const char digits[] = {4, 3, 1, 0};
		for (unsigned i = 0; i < 4; ++i)
		{
			char &digit = minutes[int(digits[i])];
			if (digit != ' ')
				continue;
			digit = '0';
			if (ambiguity < i + 1)
				ambiguity = i + 1;
		}
	}

	/* 3210.70N/13132.15E# */
	if (sscanf(posbuf, "%2u%2u.%2u%c%c%3u%2u.%2u%c%c",
			   &lat_deg, &lat_min, &lat_min_frag, &lat_hemi, &sym_table,
			   &lng_deg, &lng_min, &lng_min_frag, &lng_hemi, &sym_code) != 10)
	{
		return refuse(pb, "position fields");
	}

	if (!isSymbolTable(sym_table))
		sym_table = 0;

	if (lat_hemi == 'S' || lat_hemi == 's')
		issouth = 1;
	else if (lat_hemi != 'N' && lat_hemi != 'n')
		return 0; /* neither north or south? bail out... */

	if (lng_hemi == 'W' || lng_hemi == 'w')
		iswest = 1;
	else if (lng_hemi != 'E' && lng_hemi != 'e')
		return 0; /* neither west or east? bail out ... */

	lat = positionDegrees(lat_deg, lat_min * 100 + lat_min_frag, ambiguity);
	lng = positionDegrees(lng_deg, lng_min * 100 + lng_min_frag, ambiguity);
	pb->pos_ambiguity = ambiguity;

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
	// The symbol tells wind from course and speed (page 65).
	if (sym_code == '_' && weatherStart(rest, rest_len))
	{
		parse_aprs_wx(pb, rest, rest_len, WeatherForm::Position);
		return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
	}
	const bool waveSymbol = sym_table == '\\' && sym_code == 'N';
	const bool slashAt3 = rest_len >= 4 && rest[3] == '/';
	// Preserve the position extensions after Base91 unless a wave field follows it.
	const bool wavePrefix = waveSymbol && slashAt3 &&
		((rest[0] == '|' && waveFieldAfterBase91(rest, rest_len)) ||
		 (waveFieldStart(rest, rest_len) && decimalDigit(rest[2])));
	if ((slashAt3 && !wavePrefix) || rest[0] == 'c')
	{
		parse_aprs_comment(pb, body + 19, (unsigned int)(body_end - body - 19), CommentMode::Extension);
	}
	else if (waveSymbol)
	{
		parse_aprs_wave(pb, body + 19, (unsigned int)(body_end - body - 19));
		return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
	}
	else
	{
		parse_aprs_comment(pb, body + 19, (unsigned int)(body_end - body - 19), CommentMode::Extension);
	}

	return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
}

} // namespace fw::aprs
