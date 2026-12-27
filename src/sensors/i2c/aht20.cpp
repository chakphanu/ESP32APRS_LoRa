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
#include "../devices.h"
#include "../i2c_binding.h"
#include "temperature_humidity.h"
#include <Arduino.h>

namespace fw::sensor::aht20 {
namespace {

using fw::bus::I2cTransaction;

constexpr uint8_t busyBit = 0x80;
constexpr uint8_t calibratedBit = 0x08;
constexpr uint32_t readyTimeoutMs = 200;
constexpr uint32_t pollIntervalMs = 10;
constexpr unsigned maxPolls = readyTimeoutMs / pollIntervalMs + 1;
uint32_t generations[SOC_I2C_NUM]{};

bool validController(int controller)
{
    return controller >= 0 && controller < SOC_I2C_NUM;
}

bool validSource(I2cSensorSource source)
{
    return validController(source.controller) &&
           source.family == Family::aht20 && source.address == deviceAddress;
}

bool readyAndCalibrated(uint8_t status)
{
    return (status & (busyBit | calibratedBit)) == calibratedBit;
}

// A failed status transfer may be transient while the chip is busy.
// Bound both elapsed time and the number of polls in case the clock stalls.
bool waitReady(I2cTransaction &transaction, uint32_t minimumMs, uint8_t &status)
{
    const uint32_t start = millis();
    delay(minimumMs);
    for (unsigned poll = 0; poll < maxPolls; ++poll) {
        if (uint32_t(millis()) - start > readyTimeoutMs)
            break;
        if (transaction.receive(&status, 1) && !(status & busyBit))
            return true;

        const uint32_t elapsed = uint32_t(millis()) - start;
        if (elapsed >= readyTimeoutMs || poll + 1 == maxPolls)
            break;
        const uint32_t remaining = readyTimeoutMs - elapsed;
        delay(remaining < pollIntervalMs ? remaining : pollIntervalMs);
    }
    return false;
}

InitOutcome ensureReady(I2cTransaction &transaction, uint32_t &generation)
{
    const uint32_t current = transaction.generation();
    if (!transaction || !current)
        return InitOutcome::Attempted;
    if (generation == current)
        return InitOutcome::Succeeded;
    generation = 0;

    // ASAIR AHT20 manual, section 5.4. A ready device can already be
    // calibrated. Only issue the AHT20 initialization command if needed.
    delay(40);
    const uint8_t reset = 0xba;
    uint8_t status;
    if (!transaction.probe() || !transaction.send(&reset, 1) ||
        !waitReady(transaction, 20, status))
        return InitOutcome::Failed;
    if (!readyAndCalibrated(status)) {
        const uint8_t calibrate[] = {0xbe, 0x08, 0x00};
        if (!transaction.send(calibrate, sizeof(calibrate)) ||
            !waitReady(transaction, 10, status) || !readyAndCalibrated(status))
            return InitOutcome::Failed;
    }

    generation = current;
    return InitOutcome::Succeeded;
}

struct Measurement {
    float temperature;
    float humidity;
};

Measurement decode(const uint8_t (&data)[6])
{
    const uint32_t h = (uint32_t(data[1]) << 12) |
                       (uint32_t(data[2]) << 4) | (data[3] >> 4);
    const uint32_t t = (uint32_t(data[3] & 0x0f) << 16) |
                       (uint32_t(data[4]) << 8) | data[5];
    return {(float(t) * 200 / 0x100000) - 50,
            (float(h) * 100) / 0x100000};
}

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source)
{
    if (!validSource(source))
        return InitOutcome::Attempted;
    I2cTransaction transaction(source.device(inputs), sensorI2cTimeoutMs);
    const auto outcome = ensureReady(transaction, generations[source.controller]);
    if (outcome == InitOutcome::Failed)
        log_d("Could not initialize I2C sensor on controller %d at 0x%02x",
              source.controller, source.address);
    return outcome;
}

bool read(const Reading &reading, I2cSensorSource source)
{
    if (!validSource(source))
        return false;
    uint8_t data[6];
    {
        I2cTransaction transaction(source.device(reading.inputs), sensorI2cTimeoutMs);
        auto &generation = generations[source.controller];
        if (ensureReady(transaction, generation) != InitOutcome::Succeeded)
            return false;
        const uint8_t trigger[] = {0xac, 0x33, 0x00};
        // Avoid accepting a previous sample before the conversion starts.
        // Both the ready poll and the returned sample carry a status byte.
        uint8_t status;
        if (!transaction.send(trigger, sizeof(trigger)) ||
            !waitReady(transaction, 80, status) || !readyAndCalibrated(status) ||
            !transaction.receive(data, sizeof(data)) || !readyAndCalibrated(data[0])) {
            generation = 0;
            return false;
        }
    }
    const auto measurement = decode(data);
    publishTemperatureHumidity(reading, measurement.temperature, measurement.humidity);
    return true;
}

void invalidate(int controller)
{
    if (validController(controller))
        generations[controller] = 0;
}

} // namespace

const I2cDriver driver = {initialize, read, invalidate};

} // namespace fw::sensor::aht20
