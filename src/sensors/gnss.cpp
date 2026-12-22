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
#include "position/gnss.h"

bool fw::sensor::readGnss(const Reading &reading)
{
    if (!reading.inputs.gnss_enable) {
        log_d("Not enable GNSS");
        return false;
    }

    // SAT and HDOP from one publication. Busy or Empty (also no current
    // SAT/HDOP reading) is a failed read: the rows publish no new sample,
    // keep their previous one and retry, never record a placeholder zero.
    fw::gnss::FixQuality quality;
    if (fw::gnss::captureFixQuality(quality) != fw::data::ReadStatus::Ok)
        return false;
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
