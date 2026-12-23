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
#include "../devices.h"
#include "../i2c_binding.h"
#include "sht_profile.h"
#include "temperature_humidity.h"
#include <Arduino.h>

namespace fw::sensor::sht {
namespace {

using fw::bus::I2cTransaction;

enum class Model : uint8_t { Sht4x, Sht2x, Sht3x, Shtc1 };

struct Candidate {
    Model model;
    uint8_t address;
};

// Retain arduino-sht's explicit AUTO_DETECT_SENSORS order.
constexpr Candidate candidates[] = {
    {Model::Sht4x, 0x44},
    {Model::Sht2x, 0x40},
    {Model::Sht3x, 0x44},
    {Model::Sht3x, 0x45},
    {Model::Shtc1, 0x70}
};

struct Slot {
    uint32_t generation = 0;
    uint8_t candidate = 0;
};

// Only the sensor worker accesses these slots.
Slot slots[SOC_I2C_NUM];

bool validController(int controller)
{
    return controller >= 0 && controller < SOC_I2C_NUM;
}

SampleStatus measure(I2cTransaction &tx, Model model, Accuracy accuracy, Sample &sample)
{
    switch (model) {
    case Model::Sht4x: return readSht4x(tx, accuracy, sample);
    case Model::Sht2x: return readSht2x(tx, sample);
    case Model::Sht3x: return readSht3x(tx, accuracy, sample);
    case Model::Shtc1: return readShtc1(tx, sample);
    }
    return SampleStatus::InvalidData;
}

bool readMedium(I2cTransaction &tx, Slot &slot, Sample &sample)
{
    const auto status = measure(tx, candidates[slot.candidate].model,
                                Accuracy::Medium, sample);
    if (status == SampleStatus::TransportFailure)
        slot.generation = 0;
    return status == SampleStatus::Succeeded;
}

// If called by a read request, measure again under the confirmed lease.
InitOutcome discover(const SensorInputs &inputs, I2cSensorSource source, Slot &slot,
                     Sample *sample)
{
    uint32_t scanGeneration = 0;
    bool restarted = false;
    for (uint8_t index = 0; index < sizeof(candidates) / sizeof(candidates[0]);) {
        const auto &candidate = candidates[index];
        source.address = candidate.address;
        delay(40);
        I2cTransaction tx(source.device(inputs), sensorI2cTimeoutMs);
        const auto generation = tx.generation();
        if (!generation)
            return InitOutcome::Attempted;

        // An earlier probe result applies only to its controller generation.
        // Allow one restart from the first candidate, releasing this lease
        // before settling again.
        if (scanGeneration && scanGeneration != generation) {
            if (restarted)
                return InitOutcome::Attempted;
            restarted = true;
            scanGeneration = generation;
            index = 0;
            continue;
        }
        scanGeneration = generation;

        Sample confirmation;
        if (measure(tx, candidate.model, Accuracy::High, confirmation) != SampleStatus::Succeeded) {
            ++index;
            continue;
        }
        if (measure(tx, candidate.model, Accuracy::High, confirmation) != SampleStatus::Succeeded)
            return InitOutcome::Failed;

        slot = {generation, index};
        if (sample && !readMedium(tx, slot, *sample))
            return InitOutcome::Failed;
        return InitOutcome::Succeeded;
    }
    return InitOutcome::Failed;
}

void invalidate(int controller)
{
    if (validController(controller))
        slots[controller].generation = 0;
}

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source)
{
    if (!validController(source.controller))
        return InitOutcome::Attempted;
    auto &slot = slots[source.controller];
    if (slot.generation) {
        source.address = candidates[slot.candidate].address;
        I2cTransaction tx(source.device(inputs), sensorI2cTimeoutMs);
        const auto generation = tx.generation();
        if (!generation)
            return InitOutcome::Attempted;
        if (generation == slot.generation)
            return InitOutcome::Succeeded;
        slot.generation = 0;
    }

    // Discovery may settle and acquire a different address. The old lease
    // has already been released even if its generation changed.
    return discover(inputs, source, slot, nullptr);
}

bool read(const Reading &reading, I2cSensorSource source)
{
    if (!validController(source.controller))
        return false;
    auto &slot = slots[source.controller];
    Sample sample;
    if (slot.generation) {
        source.address = candidates[slot.candidate].address;
        I2cTransaction tx(source.device(reading.inputs), sensorI2cTimeoutMs);
        const auto generation = tx.generation();
        if (!generation)
            return false;
        if (generation != slot.generation)
            slot.generation = 0;
        else if (!readMedium(tx, slot, sample))
            return false;
    }

    if (!slot.generation &&
        discover(reading.inputs, source, slot, &sample) != InitOutcome::Succeeded)
        return false;
    publishTemperatureHumidity(reading, sample.temperature, sample.humidity);
    return true;
}

} // namespace

const I2cDriver driver = {initialize, read, invalidate};

} // namespace fw::sensor::sht
