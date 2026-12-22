#include "parse_internal.h"
#include <math.h>

namespace fw::aprs {

/*
 *	Parse a MIC-E position packet
 *
 *	APRS PROTOCOL REFERENCE 1.0.1 Chapter 10, page 42 (52 in PDF)
 *
 */

int parse_aprs_mice(pbuf_t *pb, const unsigned char *body, const unsigned char *body_end)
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

	/* check packet length */
	if (body_end - body < 8)
		return 0;
	/* check that the destination call exists and is of the right size for mic-e */
	d_start = pb->srccall_end + 1;
	if (pb->dstcall_end_or_ssid - d_start != 6)
	{
		return refuse(pb, "Mic-E destination length");
	}

	/* validate destination call:
	 * A-K characters are not used in the last 3 characters
	 * and MNO are never used
	 */
	for (i = 0; i < 3; i++)
		if (!((d_start[i] >= '0' && d_start[i] <= '9') || (d_start[i] >= 'A' && d_start[i] <= 'L') || (d_start[i] >= 'P' && d_start[i] <= 'Z')))
		{
			return refuse(pb, "Mic-E destination characters 1 to 3");
		}

	for (i = 3; i < 6; i++)
		if (!((d_start[i] >= '0' && d_start[i] <= '9') || (d_start[i] == 'L') || (d_start[i] >= 'P' && d_start[i] <= 'Z')))
		{
			return refuse(pb, "Mic-E destination characters 4 to 6");
		}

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
		return refuse(pb, "Mic-E information byte 1");
	}
	if (body[1] < 0x26 || body[1] > 0x93)
	{
		return refuse(pb, "Mic-E information byte 2");
	}
	if (body[2] < 0x1c || body[2] > 0x7f)
	{
		return refuse(pb, "Mic-E information byte 3");
	}
	if (body[3] < 0x1c || body[3] > 0x7f)
	{
		return refuse(pb, "Mic-E information byte 4");
	}
	if (body[4] < 0x1c || body[4] > 0x7d)
	{
		return refuse(pb, "Mic-E information byte 5");
	}
	if (body[5] < 0x1c || body[5] > 0x7f)
	{
		return refuse(pb, "Mic-E information byte 6");
	}
	if ((body[6] < 0x21 || body[6] > 0x7b) && body[6] != 0x7d)
	{
		return refuse(pb, "Mic-E information byte 7");
	}
	if (!isSymbolTable(body[7]))
	{
		return refuse(pb, "Mic-E symbol table");
	}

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
		return refuse(pb, "Mic-E ambiguity in the degrees");
	} // cannot use posamb here

	// convert to degrees, minutes and decimal degrees,
	//  and then to a float lat

	if (sscanf(dstcall, "%2u%2u%2u",
			   &lat_deg, &lat_min, &lat_min_frag) != 3)
	{
		return refuse(pb, "Mic-E latitude");
	}
	lat = lat_min > 59 ? NAN : (float)lat_deg + (float)lat_min / 60.0 + (float)lat_min_frag / 6000.0;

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
		return refuse(pb, "Mic-E ambiguity");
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

// The status text after the symbol (pages 54 to 56). A radio puts its type code
// before it: '>' and ']' for Kenwood. The other three mark telemetry, which is
// not decoded, and later radios use them as a type code as well.
void parseMiceStatus(pbuf_t *pb, const char *text, const char *end)
{
	if (memchr(">]`'\x1d", *text, 5))
		++text;

	// "xxx}" is the altitude in base 91, in meters above 10 km below the sea.
	if (end - text >= 4 && text[3] == '}')
	{
		int value = 0;
		for (int i = 0; i < 3 && value >= 0; ++i)
			value = text[i] >= '!' && text[i] <= '{' ? value * 91 + text[i] - '!' : -1;
		if (value >= 0)
		{
			pb->altitude = value - 10000;
			pb->flags |= F_ALT;
			text += 4;
		}
	}
	if (text < end)
		parse_aprs_comment(pb, text, end - text, CommentMode::NoExtension);
}

} // namespace fw::aprs
