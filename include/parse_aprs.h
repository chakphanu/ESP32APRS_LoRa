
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

class ParseAPRS {
	public:
		int parse_aprs(struct pbuf_t* pb);
		int parse_aprs_message(struct pbuf_t *pb);
		double direction(double lon0, double lat0, double lon1, double lat1);
		double distance(double lon0, double lat0, double lon1, double lat1);
		uint16_t passCode(char *theCall);
		String deg2lon(double deg);
		String deg2lat(double deg);
	private:
		float filter_lat2rad(float lat);
		float filter_lon2rad(float lon);
		int valid_sym_table_compressed(char c);
		int valid_sym_table_uncompressed(char c);
		int pbuf_fill_pos(struct pbuf_t *pb, const float lat, const float lng, const char sym_table, const char sym_code);
		int get_symbol_from_dstcall_twochar(const char c1, const char c2, char *sym_table, char *sym_code);
		int get_symbol_from_dstcall(struct pbuf_t *pb, char *sym_table, char *sym_code);
		int parse_aprs_nmea(struct pbuf_t *pb, const char *body, const char *body_end);
		int parse_aprs_telem(struct pbuf_t *pb, const char *body, const char *body_end);
		int parse_aprs_mice(struct pbuf_t *pb, const unsigned char *body, const unsigned char *body_end);
		int parse_aprs_compressed(struct pbuf_t *pb, const char *body, const char *body_end);
		int parse_aprs_uncompressed(struct pbuf_t *pb, const char *body, const char *body_end);
		int parse_aprs_object(struct pbuf_t *pb, const char *body, const char *body_end);
		int parse_aprs_item(struct pbuf_t *pb, const char *body, const char *body_end);
		enum class CommentMode { Position, CompressedWeather, Text };
		int parse_aprs_comment(struct pbuf_t* pb, char const* input, unsigned int const input_len, CommentMode mode = CommentMode::Position);
		unsigned int parse_aprs_comment_telemetry(struct pbuf_t *pb, char *comment, unsigned int comment_len);
		char* parse_remove_part(char const* input, unsigned int const input_len, unsigned int const part_so, unsigned int const part_eo, unsigned int* result_len);
		int parse_aprs_wx(struct pbuf_t* pb, char const* input, unsigned int const input_len, bool compressedPosition = false);
		uint8_t pkgType(const char* raw);
		int parse_aprs_wave(struct pbuf_t *pb, char const *input, unsigned int const input_len);
};

// Shared application parser, constructed in main.cpp.
extern ParseAPRS aprsParse;

#endif
