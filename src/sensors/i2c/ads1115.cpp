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
#include "../devices.h"
#include "../i2c_binding.h"
#include <Arduino.h>

namespace fw::sensor::ads1115 {
namespace {

using fw::bus::I2cTransaction;

enum class Register : uint8_t {
    Conversion = 0x00,
    Config = 0x01,
    LowThreshold = 0x02,
    HighThreshold = 0x03
};

constexpr uint16_t readyBit = 0x8000;
constexpr uint32_t conversionTimeoutMs = 20;
constexpr unsigned maxPolls = conversionTimeoutMs + 1;
struct DeviceState {
    uint32_t generation = 0;
    bool idleVerified = false;
};
DeviceState devices[SOC_I2C_NUM]{};

struct Gain {
    uint16_t pgaBits;
    float fullScaleV;
};

constexpr Gain gainFor(int controller)
{
    // Wire0 uses GAIN_TWO, Wire1 uses GAIN_ONE.
    return controller == 0 ? Gain{0x0400, 2.048f} : Gain{0x0200, 4.096f};
}

bool validController(int controller)
{
    return controller >= 0 && controller < SOC_I2C_NUM;
}

bool validSource(I2cSensorSource source)
{
    return validController(source.controller) && source.family == Family::ads1115 &&
           source.address == deviceAddress;
}

InitOutcome ensureReady(I2cTransaction &transaction, DeviceState &device)
{
    const uint32_t current = transaction.generation();
    if (!transaction || !current)
        return InitOutcome::Attempted;
    if (device.generation == current)
        return InitOutcome::Succeeded;
    device = {};
    if (!transaction.probe())
        return InitOutcome::Failed;
    device.generation = current;
    return InitOutcome::Succeeded;
}

bool writeRegister(I2cTransaction &transaction, Register reg, uint16_t value)
{
    const uint8_t command[] = {uint8_t(reg), uint8_t(uint32_t(value) >> 8), uint8_t(value)};
    return transaction.send(command, sizeof(command));
}

bool readRegister(I2cTransaction &transaction, Register reg, uint16_t &value)
{
    const uint8_t pointer = uint8_t(reg);
    uint8_t data[2];
    // Preserve a STOP between the register pointer and the read.
    if (!transaction.send(&pointer, 1) || !transaction.receive(data, sizeof(data)))
        return false;
    value = (uint32_t(data[0]) << 8) | data[1];
    return true;
}

bool waitReady(I2cTransaction &transaction, uint32_t start)
{
    // Always attempt the first status read. Bound busy polling by elapsed
    // time and by the number of attempts, even if the clock stalls.
    for (unsigned poll = 0; poll < maxPolls; ++poll) {
        if (poll != 0 && uint32_t(millis()) - start >= conversionTimeoutMs)
            break;
        uint16_t status;
        if (!readRegister(transaction, Register::Config, status))
            return false;
        if (status & readyBit)
            return true;
        if (uint32_t(millis()) - start >= conversionTimeoutMs || poll + 1 == maxPolls)
            break;
        delay(1);
    }
    return false;
}

bool readConversion(I2cTransaction &transaction, Gain gain, uint8_t channel, uint16_t &raw)
{
    // Single-ended MUX, single-shot mode, 128 SPS, ALERT/RDY mode.
    const uint16_t config = 0xc180 | gain.pgaBits | (uint32_t(channel) << 12);
    if (!writeRegister(transaction, Register::Config, config))
        return false;
    const uint32_t start = millis();
    return writeRegister(transaction, Register::HighThreshold, 0x8000) &&
           writeRegister(transaction, Register::LowThreshold, 0x0000) &&
           waitReady(transaction, start) &&
           readRegister(transaction, Register::Conversion, raw);
}

int32_t decodeCounts(uint16_t raw)
{
    return raw & 0x8000 ? int32_t(raw) - 65536 : int32_t(raw);
}

float computeVolts(int32_t counts, Gain gain)
{
    return counts * (gain.fullScaleV / 32768.0f);
}

// The lowest voltage that the data sheet allows at an input.
constexpr float minInputV = -0.3f;

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source)
{
    if (!validSource(source))
        return InitOutcome::Attempted;
    I2cTransaction transaction(source.device(inputs), sensorI2cTimeoutMs);
    const auto outcome = ensureReady(transaction, devices[source.controller]);
    if (outcome == InitOutcome::Failed)
        log_d("Could not initialize I2C sensor on controller %d at 0x%02x",
              source.controller, source.address);
    return outcome;
}

bool read(const Reading &reading, I2cSensorSource source)
{
    if (!validSource(source))
        return false;
    const int idx = reading.trigger();
    if (!reading.accepts(idx))
        return false;
    const auto channel = reading.inputs.sensor[idx].address;
    if (!validExternalAdcChannel(channel))
        return false;

    const Gain gain = gainFor(source.controller);
    uint16_t raw;
    {
        I2cTransaction transaction(source.device(reading.inputs), sensorI2cTimeoutMs);
        auto &device = devices[source.controller];
        if (ensureReady(transaction, device) != InitOutcome::Succeeded)
            return false;
        // An OS write during an active conversion cannot start a new one.
        // After probing or a failed transfer, wait for idle before selecting
        // the new channel. Never publish a conversion from a prior request.
        if ((!device.idleVerified && !waitReady(transaction, millis())) ||
            !readConversion(transaction, gain, static_cast<uint8_t>(channel), raw)) {
            device = {};
            return false;
        }
        device.idleVerified = true;
    }

    int32_t counts = decodeCounts(raw);
    if (computeVolts(counts, gain) < minInputV)
        return false;
    // An input at ground can read a little below 0 for the offset of the chip.
    if (counts < 0)
        counts = 0;
    return reading.publishRaw(idx, computeVolts(counts, gain));
}

void invalidate(int controller)
{
    if (validController(controller))
        devices[controller] = {};
}

} // namespace

const I2cDriver driver = {initialize, read, invalidate};

} // namespace fw::sensor::ads1115
