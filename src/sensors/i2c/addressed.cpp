/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "addressed.h"
#include "bme280.h"
#include "bmp280.h"
#include "ccs811.h"
#include <Arduino.h>

namespace fw::sensor {
namespace {

using fw::bus::I2cVendorLease;

// Only the sensor worker accesses these slots. A zero address marks an empty
// slot, and a zero generation marks an allocated driver that needs to begin.
// Each occupied slot owns exactly one outer driver of the tagged family.
struct Slot {
    union {
        Adafruit_BME280 *bme;
        Adafruit_BMP280 *bmp;
        Adafruit_CCS811 *ccs;
    };
    uint32_t generation;
    I2cDriver driver;
    uint8_t controller;
    uint8_t address;

    bool matches(I2cSensorSource source) const
    {
        return address != 0 && driver == source.driver &&
               controller == source.controller && address == source.address;
    }
};

Slot slots[SENSOR_NUMBER];

void release(Slot &slot)
{
    switch (slot.driver) {
    case I2cDriver::Bme: bme280::destroy(slot.bme); break;
    case I2cDriver::Bmp: bmp280::destroy(slot.bmp); break;
    case I2cDriver::Ccs: ccs811::destroy(slot.ccs); break;
    default: break;
    }
    slot = {};
}

// Called only after lease acquisition, so address and controller have
// already been validated by the device and its owner.
Slot *findOrAllocate(I2cSensorSource source, const I2cVendorLease &lease)
{
    Slot *empty = nullptr;
    for (auto &slot : slots) {
        if (slot.matches(source))
            return &slot;
        if (!slot.address && !empty)
            empty = &slot;
    }
    if (!empty)
        return nullptr;

    switch (source.driver) {
    case I2cDriver::Bme:
        empty->bme = bme280::create();
        if (!empty->bme) return nullptr;
        break;
    case I2cDriver::Bmp:
        empty->bmp = bmp280::create(lease);
        if (!empty->bmp) return nullptr;
        break;
    case I2cDriver::Ccs:
        empty->ccs = ccs811::create();
        if (!empty->ccs) return nullptr;
        break;
    default:
        return nullptr;
    }
    empty->driver = source.driver;
    empty->controller = static_cast<uint8_t>(source.controller);
    empty->address = lease.address();
    return empty;
}

InitOutcome ensureReady(Slot &slot, const I2cVendorLease &lease, uint32_t generation)
{
    if (slot.generation == generation)
        return InitOutcome::Succeeded;

    slot.generation = 0;
    bool ready = false;
    switch (slot.driver) {
    case I2cDriver::Bme:
        ready = bme280::begin(*slot.bme, lease);
        break;
    case I2cDriver::Bmp:
        ready = bmp280::begin(*slot.bmp, lease);
        break;
    case I2cDriver::Ccs:
        ready = ccs811::begin(*slot.ccs, lease);
        break;
    default:
        return InitOutcome::Attempted;
    }
    if (!ready) {
        log_d("Could not initialize I2C sensor on controller %d at 0x%02x",
              slot.controller, slot.address);
        return InitOutcome::Failed;
    }
    slot.generation = generation;
    return InitOutcome::Succeeded;
}

} // namespace

InitOutcome initializeAddressedI2c(const SensorInputs &inputs, I2cSensorSource source)
{
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    const auto generation = lease.generation();
    if (!generation)
        return InitOutcome::Attempted;
    auto *slot = findOrAllocate(source, lease);
    if (!slot)
        return InitOutcome::Attempted;
    return ensureReady(*slot, lease, generation);
}

bool readAddressedI2c(const Reading &reading, I2cSensorSource source)
{
    I2cVendorLease lease(source.device(reading.inputs), sensorI2cTimeoutMs);
    const auto generation = lease.generation();
    if (!generation)
        return false;
    auto *slot = findOrAllocate(source, lease);
    if (!slot || ensureReady(*slot, lease, generation) != InitOutcome::Succeeded)
        return false;

    switch (slot->driver) {
    case I2cDriver::Bme:
        return bme280::read(reading, *slot->bme);
    case I2cDriver::Bmp:
        return bmp280::read(reading, *slot->bmp);
    case I2cDriver::Ccs: {
        const auto result = ccs811::read(reading, *slot->ccs, source.controller);
        if (result == ccs811::ReadOutcome::Restart) {
            slot->generation = 0;
            ensureReady(*slot, lease, generation);
            log_d("CCS811 Restart boot");
        }
        return result == ccs811::ReadOutcome::Succeeded;
    }
    default:
        return false;
    }
}

void syncAddressedI2c(const SensorInputs &inputs)
{
    for (auto &slot : slots) {
        if (!slot.address)
            continue;
        const bool busEnabled = slot.controller == 0 ? inputs.i2c_enable : inputs.i2c1_enable;
        bool retained = false;
        if (busEnabled) {
            for (const auto &row : inputs.sensor) {
                if (row.enable && slot.matches(i2cSensorSource(row))) {
                    retained = true;
                    break;
                }
            }
        }
        if (!retained)
            release(slot);
    }
}

void invalidateAddressedI2c()
{
    for (auto &slot : slots)
        slot.generation = 0;
}

} // namespace fw::sensor
