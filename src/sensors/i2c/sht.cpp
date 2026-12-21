/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "sht.h"
#include <Arduino.h>
#include <SHTSensor.h>
#include <new>

namespace fw::sensor::sht {
namespace {

using fw::bus::I2cVendorLease;

SHTSensor *sht = nullptr;
I2cSensorBinding binding;

bool readSample(const Reading &reading, SHTSensor &node)
{
    node.setAccuracy(SHTSensor::SHT_ACCURACY_MEDIUM); // only supported by SHT3x
    if (node.readSample())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_TEMPERATURE)
            {
                reading.sample(i, node.getTemperature()); // Temperature
            }
            else if (reading.inputs.sensor[i].type == SENSOR_HUMIDITY)
            {
                reading.sample(i, node.getHumidity()); // Humidity
            }
        }
        return true;
    }
    return false;
}

} // namespace

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source)
{
    if (binding.occupied())
        return InitOutcome::Attempted;
    // Match arduino-sht's AUTO_DETECT_SENSORS order. Each explicit type fixes
    // the library's actual address, so the lease describes every probe.
    static constexpr struct {
        SHTSensor::SHTSensorType type;
        uint8_t address;
    } candidates[] = {
        {SHTSensor::SHT4X, 0x44},
        {SHTSensor::SHT2X, 0x40},
        {SHTSensor::SHT3X, 0x44},
        {SHTSensor::SHT3X_ALT, 0x45},
        {SHTSensor::SHTC1, 0x70}
    };
    for (const auto &candidate : candidates) {
        source.address = candidate.address;
        // The autodetect library waits before each probe. Do not hold a
        // controller lock while settling.
        delay(40);
        I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
        if (!lease) {
            // Discovery did not complete. Leave the slot free for an explicit
            // initialization retry instead of retaining a partial binding.
            delete sht;
            sht = nullptr;
            binding = {};
            return InitOutcome::Attempted;
        }
        if (!sht) {
            sht = new (std::nothrow) SHTSensor(candidate.type);
            if (!sht)
                return InitOutcome::Attempted;
        }
        binding.bind(source);
        sht->mSensorType = candidate.type;
        if (sht->init(*lease.wire())) {
            // AUTO_DETECT also confirms the selected type with a second read.
            binding.ready = sht->readSample();
            return binding.ready ? InitOutcome::Succeeded : InitOutcome::Failed;
        }
    }
    return InitOutcome::Failed;
}

bool read(const Reading &reading, I2cSensorSource source)
{
    if (!binding.occupied())
        return false;
    source.address = binding.address;
    if (!binding.matches(source))
        return false;
    if (!binding.ready)
        return false;
    I2cVendorLease lease(source.device(reading.inputs), sensorI2cTimeoutMs);
    if (!lease)
        return false;
    return readSample(reading, *sht);
}

} // namespace fw::sensor::sht
