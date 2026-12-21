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
#include "gnss/task.h"
#include <TinyGPS++.h>

bool fw::sensor::readGnss(const Reading &reading)
{
    if (reading.inputs.gnss_enable)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_SAT_NUM)
            {
                reading.sample(i, (double)gps.satellites.value()); // gps num
            }
            else if (reading.inputs.sensor[i].type == SENSOR_SAT_HDOP)
            {
                reading.sample(i, (double)gps.hdop.hdop()); // HDOP
            }
        }
        return true;
    }
    log_d("Not enable GNSS");
    return false;
}
