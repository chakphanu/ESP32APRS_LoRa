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
				isSymbolTable(overlay))
			{
				if (!get_symbol_from_dstcall_twochar(d_start[3], d_start[4], sym_table, sym_code))
					return 0;
				*sym_table = overlay;
				return 1;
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

// The symbol of the source SSID, for a packet that has none elsewhere (page 93).
// Without an SSID there is no symbol.
static char ssidSymbolCode(const pbuf_t *pb)
{
	static const char codes[] = "aUfbYX's><OjRkv";
	const char *end = pb->srccall_end, *digit = end;
	while (digit > pb->data && decimalDigit(digit[-1]))
		--digit;
	if (digit == pb->data || digit[-1] != '-' || end == digit || end - digit > 2)
		return 0;
	const int ssid = decimalField(digit, end - digit);
	return ssid >= 1 && ssid <= 15 ? codes[ssid - 1] : 0;
}

// One field of a sentence, without the commas around it.
struct Field
{
	const char *text;
	const char *end;
	bool is(char c) const { return end - text == 1 && *text == c; }
};

// The field with this index; the name of the sentence is field 0. Empty if the
// sentence is shorter. The checksum does not belong to the last field.
static Field sentenceField(const char *text, const char *end, int index)
{
	for (; index > 0 && text < end && *text != '*'; ++text)
		if (*text == ',')
			--index;
	const char *stop = text;
	while (stop < end && *stop != ',' && *stop != '*')
		++stop;
	return {text, stop};
}

// "ddmm.mm" or "dddmm.mm" and the hemisphere, or not a number.
static float coordinate(Field value, Field hemisphere, int degreeDigits, char positive, char negative)
{
	// Both parts have a fixed number of digits before the point.
	if (value.end - value.text < degreeDigits + 2 || decimalField(value.text, degreeDigits + 2) < 0)
		return NAN;
	const int degrees = decimalField(value.text, degreeDigits);
	const double minutes = decimalNumber(value.text + degreeDigits, value.end);
	if (!(minutes < 60))
		return NAN;
	const char side = hemisphere.end - hemisphere.text == 1 ? toupper(*hemisphere.text) : 0;
	const float result = degrees + minutes / 60.0;
	return side == positive ? result : side == negative ? -result : NAN;
}

/*
 *	Parse NMEA position packets (APRS101 pages 25 and 34).
 *
 *	A sentence that has no usable position keeps the station and its symbol.
 */

int parse_aprs_nmea(pbuf_t *pb, const char *body, const char *body_end)
{
	// The final status is a one-byte field even when the TNC kept CR/LF.
	while (body_end > body && (body_end[-1] == '\r' || body_end[-1] == '\n' || body_end[-1] == '\0'))
		--body_end;
	const auto starts = [body, body_end](const char *name) {
		const size_t length = strlen(name);
		return size_t(body_end - body) >= length && !memcmp(body, name, length);
	};
	const auto field = [body, body_end](int index) { return sentenceField(body, body_end, index); };

	if (starts("ULT"))
	{
		/* Ah..  "$ULT..." - that is, Ultimeter 2000 weather instrument */
		pb->packettype |= T_WX;
		return 1;
	}

	int latitude;
	bool valid;
	if (starts("GPGGA,")) // hhmmss.dd,xxmm.dddd,N,yyymm.dddd,E,quality,...
	{
		latitude = 2;
		const Field quality = field(6);
		valid = quality.end - quality.text == 1 && *quality.text >= '1' && *quality.text <= '9';
	}
	else if (starts("GPGLL,")) // xxmm.dddd,N,yyymm.dddd,E,hhmmss.dd,status
	{
		latitude = 1;
		// Legacy GLL ends after the longitude hemisphere. A sentence with
		// time and status must explicitly report an active fix.
		const char *afterLongitude = field(4).end;
		valid = afterLongitude == body_end || *afterLongitude == '*' || field(6).is('A');
	}
	else if (starts("GPRMC,")) // hhmmss.dd,status,xxmm.dddd,N,yyymm.dddd,E,knots,course,...
	{
		latitude = 3;
		valid = field(2).is('A');
		const Field speed = field(7), course = field(8);
		const double knots = decimalNumber(speed.text, speed.end);
		const double degrees = decimalNumber(course.text, course.end);
		if (valid && knots < 1000)
		{
			pb->flags |= F_CSRSPD;
			pb->speed = knots * KNOT_TO_KMH;
			// The report has 360 for north and zero for unknown. A station
			// that stands still sends 0 for both.
			if (degrees <= 360 && (degrees >= 1 || knots > 0))
				pb->course = degrees < 1 ? 360 : (unsigned short)degrees;
		}
	}
	else if (starts("PNTS,1,")) // Alinco EJ-41U: type,dd,mm,yyyy,hhmmss,xxmm.ddd,N,yyymm.ddd,E,...
	{
		latitude = 7;
		valid = field(2).end - field(2).text == 1;
	}
	else
	{
		// Recognized but ignored.
		return starts("GPGSA,") || starts("GPVTG,") || starts("GPGSV,");
	}

	const float lat = valid ? coordinate(field(latitude), field(latitude + 1), 2, 'N', 'S') : NAN;
	const float lng = coordinate(field(latitude + 2), field(latitude + 3), 3, 'E', 'W');
	pb->packettype |= T_POSITION;
	char sym_table = 0, sym_code = 0;
	if (!get_symbol_from_dstcall(pb, &sym_table, &sym_code))
	{
		sym_code = ssidSymbolCode(pb);
		sym_table = sym_code ? '/' : 0;
	}
	return pbuf_fill_pos(pb, lat, lng, sym_table, sym_code);
}

} // namespace fw::aprs
