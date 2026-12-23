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
#include "../devices.h"
#include "../i2c_binding.h"
#include <Arduino.h>
#include <MCP342x.h>

namespace fw::sensor::mcp342x {
namespace {

using fw::bus::I2cDevice;
using fw::bus::I2cTransaction;
using fw::bus::I2cVendorLease;

constexpr uint8_t startBit = 0x80;
constexpr uint8_t oneShot18BitGain1 = 0x0c;
constexpr uint32_t conversionDelayMs = 266;
constexpr uint32_t conversionTimeoutUs = 1000000;
// Bound the loop even if the microsecond clock stops advancing.
constexpr unsigned maxPolls = conversionTimeoutUs / 1000 + 1;

// Only the sensor worker accesses these fields. Once the first access is
// granted, no subsequent init or read may broadcast a general call.
bool accessed = false;
uint32_t readyGeneration = 0;

bool validSource(I2cSensorSource source)
{
    return source.controller == 0 && source.controller < SOC_I2C_NUM &&
           source.family == Family::mcp342x && source.address == deviceAddress;
}

// The vendor's general call uses the global primary controller internally.
// The owner maps controller zero to that controller; all other I/O uses
// the device handle directly.
bool resetOnFirstInit(I2cDevice device)
{
    I2cVendorLease lease(device, sensorI2cTimeoutMs);
    if (!lease.generation())
        return false;

    accessed = true;
    MCP342x::generalCallReset();
    return true;
}

InitOutcome ensureReady(I2cTransaction &transaction)
{
    const auto generation = transaction.generation();
    if (!generation)
        return InitOutcome::Attempted;
    accessed = true;
    if (readyGeneration == generation)
        return InitOutcome::Succeeded;

    readyGeneration = 0;
    uint8_t data;
    if (!transaction.receive(&data, 1))
        return InitOutcome::Failed;

    readyGeneration = generation;
    return InitOutcome::Succeeded;
}

int32_t decode(const uint8_t (&data)[4])
{
    // In 18-bit mode, the six high bits duplicate the sign bit.
    const int32_t raw = (int32_t(data[0] & 0x03) << 16) |
                        (int32_t(data[1]) << 8) | data[2];
    return (raw & 0x20000) ? raw - 0x40000 : raw;
}

bool convertAndRead(I2cDevice device, uint8_t config, int32_t &value)
{
    uint32_t start;
    uint32_t generation;
    {
        I2cTransaction transaction(device, sensorI2cTimeoutMs);
        if (ensureReady(transaction) != InitOutcome::Succeeded)
            return false;

        generation = transaction.generation();
        const uint8_t command = config | startBit;
        if (!transaction.send(&command, 1)) {
            readyGeneration = 0;
            return false;
        }
        start = micros();
    }

    // Keep the vendor's conversion delay, but release the bus while the
    // device is converting. Each poll verifies the original generation.
    delay(conversionDelayMs);
    for (unsigned poll = 0; poll < maxPolls; ++poll) {
        const uint32_t elapsed = uint32_t(micros()) - start;
        if (elapsed >= conversionTimeoutUs)
            break;
        const uint32_t remainingMs = (conversionTimeoutUs - elapsed) / 1000;
        const uint32_t timeoutMs = remainingMs < sensorI2cTimeoutMs ?
                                   remainingMs : sensorI2cTimeoutMs;

        uint8_t data[4];
        {
            I2cTransaction transaction(device, timeoutMs);
            const auto current = transaction.generation();
            if (!current)
                return false;
            if (current != generation) {
                readyGeneration = 0;
                return false;
            }
            if (uint32_t(micros()) - start >= conversionTimeoutUs)
                break;
            if (transaction.receive(data, sizeof(data)) && data[3] == config) {
                value = decode(data);
                return true;
            }
        }

        // The vendor checks for a successful result before the deadline.
        if (uint32_t(micros()) - start >= conversionTimeoutUs)
            break;
        if (poll + 1 < maxPolls)
            delay(1);
    }

    readyGeneration = 0;
    return false;
}

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source)
{
    if (!validSource(source))
        return InitOutcome::Attempted;
    const auto device = source.device(inputs);
    if (!accessed) {
        if (!resetOnFirstInit(device))
            return InitOutcome::Attempted;
        delay(1); // MCP342x needs 300 us to settle.
    }

    I2cTransaction transaction(device, sensorI2cTimeoutMs);
    return ensureReady(transaction);
}

bool read(const Reading &reading, I2cSensorSource source)
{
    if (!validSource(source))
        return false;
    const int idx = reading.trigger();
    if (!reading.accepts(idx))
        return false;
    const auto channel = reading.inputs.sensor[idx].address;
    if (!validExternalAdcChannel(channel)) {
        log_e("MCP342x invalid channel %u on row %d", unsigned(channel), idx);
        return false;
    }

    int32_t value;
    const uint8_t config = oneShot18BitGain1 | (channel << 5);
    if (!convertAndRead(source.device(reading.inputs), config, value))
        return false;

    reading.publishRaw(idx, value);
    return true;
}

void invalidate(int controller)
{
    if (controller == 0)
        readyGeneration = 0;
}

} // namespace

const I2cDriver driver = {initialize, read, invalidate};

} // namespace fw::sensor::mcp342x
