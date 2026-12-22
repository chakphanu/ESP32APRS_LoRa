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

    // SAT and HDOP from one publication. Busy is a failed read: the rows keep
    // their previous sample and retry. Empty means that the receiver has no
    // current SAT/HDOP reading, so the rows become invalid until it returns.
    fw::gnss::FixQuality quality;
    const auto status = fw::gnss::captureFixQuality(quality);
    if (status == fw::data::ReadStatus::Busy)
        return false;
    const bool current = status == fw::data::ReadStatus::Ok;
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        if (!reading.accepts(i))
            continue;
        const auto type = reading.inputs.sensor[i].type;
        if (type != SENSOR_SAT_NUM && type != SENSOR_SAT_HDOP)
            continue;
        if (!current)
            reading.invalidate(i);
        else if (type == SENSOR_SAT_NUM)
            reading.publish(i, Measured::count(quality.satellites));
        else
            reading.publish(i, Measured::count(quality.hdop()));
    }
    return current;
}
