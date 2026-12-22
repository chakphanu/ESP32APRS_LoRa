#pragma once

// Shared by the src/aprs/parse_*.cpp files only. Callers use parse_aprs.h.
// The decoders see the packet and nothing else: no clock, settings, log or
// Arduino header. tests/aprs_parser compiles them without one.

#include <ctype.h>
#include <pbuf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "position_format.h"

namespace fw::aprs {

/// Nautical miles per hour to kilometers per hour.
constexpr double KNOT_TO_KMH = 1.852;

/// Miles per hour to kilometers per hour.
constexpr double MPH_TO_KMH = 1.609344;

// Uncompressed positions carry an overlay digit as is. Compressed positions
// replace 0-9 with a-j, see isCompressedSymbolTable().
constexpr bool isSymbolTable(char c)
{
	return c == '/' || c == '\\' || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

constexpr bool decimalDigit(char c)
{
	return c >= '0' && c <= '9';
}

inline bool unknownThreeDigitField(const char *text)
{
	return !memcmp(text, "...", 3) || !memcmp(text, "   ", 3) || !memcmp(text, "VVV", 3);
}

inline unsigned int commentTextLength(const char *text, unsigned int length)
{
	if (length && text[length - 1] == '\0')
		--length;
	return length;
}

inline void setComment(pbuf_t *pb, const char *text, unsigned int length)
{
	pb->comment = length ? const_cast<char *>(text) : NULL;
	pb->comment_len = length;
}

inline int refuse(pbuf_t *pb, const char *reason)
{
	pb->refusal = reason;
	return 0;
}

// parse_packet.cpp
int parsePacket(pbuf_t *pb);

// parse_position.cpp
float positionDegrees(unsigned degrees, unsigned hundredths, unsigned ambiguity);
int pbuf_fill_pos(pbuf_t *pb, float lat, float lng, char sym_table, char sym_code);
int parse_aprs_compressed(pbuf_t *pb, const char *body, const char *body_end);
int parse_aprs_uncompressed(pbuf_t *pb, const char *body, const char *body_end);

// parse_nmea.cpp and parse_mice.cpp
int parse_aprs_nmea(pbuf_t *pb, const char *body, const char *body_end);
int parse_aprs_mice(pbuf_t *pb, const unsigned char *body, const unsigned char *body_end);
void parseMiceStatus(pbuf_t *pb, const char *text, const char *end);

// parse_weather.cpp
enum class WeatherForm { NoPosition, Position, CompressedPosition };
int parse_aprs_wx(pbuf_t *pb, const char *input, unsigned int input_len, WeatherForm form);
int parse_aprs_wave(pbuf_t *pb, const char *input, unsigned int input_len);
bool weatherStart(const char *text, unsigned int len);
bool waveFieldStart(const char *text, unsigned int len);
bool waveFieldAfterBase91(const char *text, unsigned int len);

// parse_telemetry.cpp
int parse_aprs_telem(pbuf_t *pb, const char *body, const char *body_end);
unsigned int parse_aprs_comment_telemetry(pbuf_t *pb, char *comment, unsigned int comment_len);
unsigned int base91BlockLength(const char *text, unsigned int len);
void decodeCommentTelemetry(pbuf_t *pb, const char *block, unsigned int block_len);

// parse_comment.cpp
// Only an uncompressed position has a data extension after it. The others carry
// their course and speed or wind themselves (APRS101 pages 27, 36 and 49).
enum class CommentMode { Extension, NoExtension, Text };
int parse_aprs_comment(pbuf_t *pb, const char *input, unsigned int input_len,
					   CommentMode mode);
char *parse_remove_part(const char *input, unsigned int input_len, unsigned int part_so,
						unsigned int part_eo, unsigned int *result_len);
int decimalField(const char *text, unsigned int len);
double decimalNumber(const char *text, const char *end);

} // namespace fw::aprs
