/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "aht20.h"
#include <Arduino.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_AHTX0.h>
#include <new>

namespace fw::sensor::aht20 {
namespace {

using fw::bus::I2cVendorLease;

Adafruit_AHTX0 *aht = nullptr;
I2cSensorBinding binding;

bool readSample(const Reading &reading, Adafruit_AHTX0 &node)
{
    sensors_event_t humidity, temp;
    if (!node.getEvent(&humidity, &temp)) return false;
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!reading.accepts(i)) continue;
        if (reading.inputs.sensor[i].type == SENSOR_TEMPERATURE)
        {
            reading.sample(i, temp.temperature); // Temperature
        }
        else if (reading.inputs.sensor[i].type == SENSOR_HUMIDITY)
        {
            reading.sample(i, humidity.relative_humidity); // Humidity
        }
    }
    return true;
}

} // namespace

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source)
{
    if (binding.occupied())
        return InitOutcome::Attempted;
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    if (!lease)
        return InitOutcome::Attempted;
    aht = new (std::nothrow) Adafruit_AHTX0();
    if (!aht) return InitOutcome::Attempted;
    binding.bind(source);
    binding.ready = aht->begin(lease.wire());
    if (!binding.ready)
        log_d("Could not initialize I2C sensor on controller %d at 0x%02x",
              source.controller, source.address);
    return binding.ready ? InitOutcome::Succeeded : InitOutcome::Failed;
}

bool read(const Reading &reading, I2cSensorSource source)
{
    if (!binding.occupied())
        return false;
    if (!binding.matches(source))
        return false;
    if (!binding.ready)
        return false;
    I2cVendorLease lease(source.device(reading.inputs), sensorI2cTimeoutMs);
    if (!lease)
        return false;
    return readSample(reading, *aht);
}

} // namespace fw::sensor::aht20
