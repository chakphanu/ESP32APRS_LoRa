/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "ccs811.h"
#include "../devices.h"
#include "bus/i2c_device.h"
#include <Arduino.h>
#include <Adafruit_CCS811.h>
#include <new>

namespace fw::sensor::ccs811 {

Adafruit_CCS811 *create()
{
    return new (std::nothrow) Adafruit_CCS811();
}

void destroy(Adafruit_CCS811 *node)
{
    delete node;
}

bool begin(Adafruit_CCS811 &node, const fw::bus::I2cVendorLease &lease)
{
    const bool ready = node.begin(lease.address(), lease.wire());
    if (ready)
        node.setTempOffset(0);
    return ready;
}

ReadOutcome read(const Reading &reading, Adafruit_CCS811 &node, int controller)
{
    if (!node.available()) {
        if (controller == 0 && node.checkError())
            return ReadOutcome::Restart;
        return ReadOutcome::Failed;
    }

    if (!node.readData())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_CO2)
            {
                reading.sample(i, (double)node.geteCO2()); // Co2
                log_d("CCS811 Co2 %d PPM",node.geteCO2());
            }
            else if (reading.inputs.sensor[i].type == SENSOR_TVOC)
            {
                reading.sample(i, (double)node.getTVOC()); // TVOC
            }
        }
        return ReadOutcome::Succeeded;
    }
    return ReadOutcome::Failed;
}

} // namespace fw::sensor::ccs811
