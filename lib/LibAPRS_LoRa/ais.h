#ifndef PROTOCOL_AIS_H
#define PROTOCOL_AIS_H

#include <Arduino.h>

void ais_to_nmea (unsigned char *ais, int ais_len, char *nmea, int nmea_size);

// Buffers for one received message, kept off the stack of the caller. The
// owner converts one message at a time; the results stay in it until then.
struct AisWorkspace
{
	char nmea[256];			// sentence of the received message
	char fields[240];		// copy that ais_parse splits at the commas
	unsigned char bits[256];	// payload unpacked by ais_parse
	char description[64];
	char comment[64];		// name, callsign and destination of the ship
	char packet[128];		// TNC2 text of the APRS object
};

int ais_parse (AisWorkspace &work, char *sentence, int quiet, char *descr, int descr_size, char *mssi, int mssi_size, double *odlat, double *odlon,
			float *ofknots, float *ofcourse, float *ofalt_m, char *symtab, char *symbol, char *comment, int comment_size);

int ais_check_length (int type, int length);
// Converts work.nmea to an APRS object in work.packet. Returns the length
// of the packet, 0 when the message has no usable position.
size_t ais2aprs(AisWorkspace &work);

#endif