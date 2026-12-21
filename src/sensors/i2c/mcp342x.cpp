/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "mcp342x.h"
#include <Arduino.h>
#include <Wire.h>
#include <MCP342x.h>
#include <new>

namespace fw::sensor::mcp342x {
namespace {

using fw::bus::I2cVendorLease;

MCP342x *mcp342x = nullptr;
I2cSensorBinding binding;

bool readSample(const Reading &reading, MCP342x &node, int idx)
{
    uint8_t port = reading.inputs.sensor[idx].address;
    long value = 0;
    MCP342x::Channel channel = MCP342x::channel1;
    MCP342x::Config status;
    if(port == 0){
        channel = MCP342x::channel1; // Channel 1
    }
    else if(port == 1){
        channel = MCP342x::channel2; // Channel 2
    }
    else if(port == 2){
        channel = MCP342x::channel3; // Channel 3
    }
    else if(port == 3){
        channel = MCP342x::channel4; // Channel 4
    }
    else{
        log_e("MCP342x Invalid idx %d ,port %d",idx, port);
        return false;
    }
    uint8_t err = node.convertAndRead(channel, MCP342x::oneShot,
        MCP342x::resolution18, MCP342x::gain1,
        1000000, value, status);
    //log_d("MCP342x idx: %i port: %i value: %d",idx,port, value);
    if (!err)
    {
        if (!reading.accepts(idx)) return false;
        reading.sample(idx, (double)value); //update sensor value
        return true;
    }
    return false;
}

} // namespace

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source)
{
    if (binding.occupied())
        return InitOutcome::Attempted;
    // MCP342x uses the global Wire controller internally, including reset.
    {
        I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
        if (!lease || lease.wire() != &Wire)
            return InitOutcome::Attempted;
        MCP342x::generalCallReset();
    }
    delay(1); // MCP342x needs 300 us to settle.
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    if (!lease || lease.wire() != &Wire)
        return InitOutcome::Attempted;
    mcp342x = new (std::nothrow) MCP342x(lease.address());
    if (!mcp342x)
        return InitOutcome::Attempted;
    binding.bind(source);
    auto *wire = lease.wire();
    const auto received = wire->requestFrom(lease.address(), static_cast<uint8_t>(1));
    const bool validByte = wire->available() > 0 && wire->read() >= 0;
    while (wire->available())
        wire->read();
    binding.ready = received == 1 && validByte;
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
    return lease.wire() == &Wire && readSample(reading, *mcp342x, reading.trigger());
}

} // namespace fw::sensor::mcp342x
