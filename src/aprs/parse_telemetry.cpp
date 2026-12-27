#include "parse_internal.h"
#include <algorithm>
#include <limits>

namespace fw::aprs {

static bool fitsTelemetryValue(double value)
{
	constexpr double limit = std::numeric_limits<float>::max();
	return value >= -limit && value <= limit;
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
		const double value = atof(number);
		coefficient = fitsTelemetryValue(value) ? static_cast<float>(value) : 0;
	}
}

int parse_aprs_telem(pbuf_t *pb, const char *body, const char *body_end)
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
			// atoi() has no defined result for a number that does not fit.
			const long sequence = strtol(p, NULL, 10);
			pb->telemetry.seq = std::min(std::max(sequence, long(INT32_MIN)), long(INT32_MAX));
			p = (char *)memchr(p, ',', body_end - p);
			if (!p)
				return 1;
			++p;
		}
		for (int ch = 0; ch < 5 && p < body_end; ++ch)
		{
			// Three digits in the standard. Stations send fractions and negative
			// values as well, but anything else is no value.
			const char *comma = (const char *)memchr(p, ',', body_end - p);
			const char *stop = comma ? comma : body_end;
			while (stop > p && (stop[-1] == ' ' || stop[-1] == '\0'))
				--stop;
			while (p < stop && *p == ' ')
				++p;
			const bool negative = p < stop && *p == '-';
			const double value = decimalNumber(p + negative, stop);
			if (fitsTelemetryValue(value))
			{
				pb->telemetry.val[ch] = static_cast<float>(negative ? -value : value);
				pb->telemetry.valid |= 1u << ch;
			}
			if (!comma)
				return 1;
			p = (char *)comma + 1;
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

	// pbuf_fill_pos(pb, lat, lng, 0, 0);
	return 1; // okay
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
unsigned int base91BlockLength(const char *text, unsigned int len)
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

void decodeCommentTelemetry(pbuf_t *pb, const char *block, unsigned int block_len)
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
}

/*
 * Extract the first Base-91 telemetry block from a comment.
 * WX and wave callers can pass a buffer length longer than the text.
 */
unsigned int parse_aprs_comment_telemetry(pbuf_t *pb, char *comment, unsigned int comment_len)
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

} // namespace fw::aprs
