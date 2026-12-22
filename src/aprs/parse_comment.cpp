#include "parse_internal.h"
#include <math.h>

namespace fw::aprs {

/// Feet to meters.
static constexpr double FT_TO_M = 0.3048;

char *parse_remove_part(char const *input, unsigned int const input_len, unsigned int const part_so, unsigned int const part_eo, unsigned int *result_len)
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

// Read a fixed-width decimal field without looking beyond its span.
int decimalField(const char *text, unsigned int len)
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

// Digits with at most one point, or not a number. The names, exponents and
// other bases that the C library takes do not belong here.
double decimalNumber(const char *text, const char *end)
{
	double value = 0, scale = 0;
	bool digits = false;
	for (; text < end; ++text)
	{
		if (*text == '.' && !scale)
		{
			scale = 1;
			continue;
		}
		if (!decimalDigit(*text))
			return NAN;
		digits = true;
		value = value * 10 + (*text - '0');
		scale *= 10;
	}
	return !digits ? NAN : scale ? value / scale : value;
}

int parse_aprs_comment(pbuf_t *pb, char const *input, unsigned int const input_len, CommentMode mode)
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
	if (mode == CommentMode::Extension && rest_len >= 7 && rest[3] == '/')
	{
		const int course = decimalField(rest, 3);
		const int speed = decimalField(rest + 4, 3);
		if (((course >= 0 && course <= 360) || unknownThreeDigitField(rest)) &&
			(speed >= 0 || unknownThreeDigitField(rest + 4)))
		{
			// "000/000", ".../..." and blanks mean that neither is known.
			if (course > 0 || speed > 0)
				pb->flags |= F_CSRSPD;
			if (course > 0)
				pb->course = course;
			if (speed > 0)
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

} // namespace fw::aprs
