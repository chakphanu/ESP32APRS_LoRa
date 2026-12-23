#include <Arduino.h>
#include <math.h>
#include <parse_aprs.h>
#include <string.h>
#include "parse_internal.h"

ParseAPRS aprsParse;

/// Degrees to radians.
#define DEG2RAD(x) (x / 360 * 2 * PI)
/// Radians to degrees.
#define RAD2DEG(x) (x * (180 / PI))

int ParseAPRS::parse_aprs(struct pbuf_t *pb)
{
	const int result = fw::aprs::parsePacket(pb);
	if (pb->refusal)
		log_d("APRS refused, %s: %.*s", pb->refusal, pb->packet_len, pb->data);
	return result;
}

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
