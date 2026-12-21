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
#include "board/adc.h"
#include <Arduino.h>

bool fw::sensor::readLogic(const Reading &reading)
{
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (!reading.accepts(i))
            continue;
        const auto pin = reading.inputs.sensor[i].address;
        if (!fw::board::availableForDigitalInput(pin))
            return false;
        double val = 0;
        if (digitalRead(pin))
            val = 1;
        reading.sample(i, val);
        break;
    }
    return true;
}
