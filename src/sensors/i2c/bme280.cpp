/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "bme280.h"
#include "../devices.h"
#include "bus/i2c_device.h"
#include <Arduino.h>
#include <Adafruit_BME280.h>
#include <new>

namespace fw::sensor::bme280 {
namespace {

Adafruit_BME280 *create()
{
    return new (std::nothrow) Adafruit_BME280();
}

void destroy(Adafruit_BME280 *node)
{
    delete node;
}

bool begin(Adafruit_BME280 &node, const fw::bus::I2cVendorLease &lease)
{
    return node.begin(lease.address(), lease.wire());
}

bool read(const Reading &reading, Adafruit_BME280 &node)
{
    bool result;
    node.setSampling(Adafruit_BME280::MODE_FORCED,
                     Adafruit_BME280::SAMPLING_X2, // temperature
                     Adafruit_BME280::SAMPLING_X4, // pressure
                     Adafruit_BME280::SAMPLING_X2, // humidity
                     Adafruit_BME280::FILTER_X16);
    result = node.takeForcedMeasurement(); // has no effect in normal mode
    if (result)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_TEMPERATURE)
            {
                reading.publish(i, Measured::celsius(node.readTemperature()));
            }
            else if (reading.inputs.sensor[i].type == SENSOR_HUMIDITY)
            {
                reading.publish(i, Measured::relativeHumidity(node.readHumidity()));
            }
            else if (reading.inputs.sensor[i].type == SENSOR_PRESSURE)
            {
                reading.publish(i, Measured::pascal(node.readPressure()));
            }
        }
        return true;
    }
    return false;
}

} // namespace

const AddressedDriver driver = {
    [](const fw::bus::I2cVendorLease &) -> void * { return create(); },
    [](void *device) { destroy(static_cast<Adafruit_BME280 *>(device)); },
    [](void *device, const fw::bus::I2cVendorLease &lease) {
        return begin(*static_cast<Adafruit_BME280 *>(device), lease);
    },
    [](const Reading &reading, void *device, int) {
        return read(reading, *static_cast<Adafruit_BME280 *>(device)) ? ReadOutcome::Succeeded
                                                            : ReadOutcome::Failed;
    },
};

} // namespace fw::sensor::bme280
