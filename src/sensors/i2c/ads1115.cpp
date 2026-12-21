/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "ads1115.h"
#include <Arduino.h>
#include <Adafruit_ADS1X15.h>
#include <new>

namespace fw::sensor::ads1115 {
namespace {

using fw::bus::I2cVendorLease;

Adafruit_ADS1115 *ads = nullptr;
I2cSensorBinding binding;

bool readSample(const Reading &reading, Adafruit_ADS1115 &node, int idx)
{
    int16_t adc=0;
    uint8_t port = reading.inputs.sensor[idx].address;
    adc = node.readADC_SingleEnded(port);
    if(adc>0){
        if (reading.inputs.sensor[idx].type == SENSOR_VOLTAGE)
        {
            reading.sample(idx, node.computeVolts(adc)); // Voltage
        }else{
            reading.sample(idx, (double)adc); //update sensor value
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
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    if (!lease)
        return InitOutcome::Attempted;
    ads = new (std::nothrow) Adafruit_ADS1115();
    if (!ads) return InitOutcome::Attempted;
    binding.bind(source);
    binding.ready = ads->begin(lease.address(), lease.wire());
    ads->setGain(source.controller == 0 ? GAIN_TWO : GAIN_ONE);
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
    return readSample(reading, *ads, reading.trigger());
}

} // namespace fw::sensor::ads1115
