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
#include "board/tsens.h"

bool fw::sensor::readCpuTemperature(const Reading &reading)
{
    int first = 0;
    while (first < SENSOR_NUMBER && !reading.accepts(first))
        ++first;
    if (first == SENSOR_NUMBER || !reading.canSample(first))
        return false;

    float temperature;
    const bool measured = board::readChipTemperature(temperature);
    bool triggerSucceeded = false;
    for (int i = first; i < SENSOR_NUMBER; ++i)
    {
        if (!reading.accepts(i))
            continue;
        if (!measured)
        {
            reading.fail(i);
            continue;
        }

        const bool sampled = reading.publish(i, Measured::celsius(temperature));
        if (i == reading.trigger())
            triggerSucceeded = sampled;
    }
    return triggerSucceeded;
}
