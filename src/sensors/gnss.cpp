/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "local_inputs.h"
#include <Arduino.h>
#include "gnss/quality.h"

bool fw::sensor::readGnss(const Reading &reading)
{
    if (!reading.inputs.gnss_enable) {
        log_d("Not enable GNSS");
        return false;
    }

    const auto quality = fw::gnss::fixQuality();
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        if (!reading.accepts(i))
            continue;
        const auto type = reading.inputs.sensor[i].type;
        if (type == SENSOR_SAT_NUM)
            reading.sample(i, quality.satellites);
        else if (type == SENSOR_SAT_HDOP)
            reading.sample(i, quality.hdop());
    }
    return true;
}
