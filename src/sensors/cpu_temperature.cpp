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
#include <ESPCPUTemp.h>

bool fw::sensor::readCpuTemperature(const Reading &reading)
{
    ESPCPUTemp tempSensor;

    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (!reading.accepts(i))
            continue;
        if (tempSensor.begin())
        {
            float temperature = tempSensor.getTemp();
            reading.sample(i, (double)temperature);
        }
        else
        {
            log_d("CPU Temp Sensor not available");
            return false;
        }
    }
    return true;
}
