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
#include "sensor_drivers.h"
#include <Arduino.h>

namespace fw::sensor {
namespace {

using fw::bus::I2cVendorLease;

// Only the sensor worker accesses these slots. A zero address marks an empty
// slot, and a zero generation marks an allocated driver that needs to begin.
// Each occupied slot owns exactly one outer driver of its family.
struct Slot {
    void *device;
    uint32_t generation;
    Family family;
    uint8_t controller;
    uint8_t address;

    bool matches(I2cSensorSource source) const
    {
        return address != 0 && family == source.family &&
               controller == source.controller && address == source.address;
    }
};

Slot slots[SENSOR_NUMBER];

// An occupied slot has a family that is in this product.
const AddressedDriver &driverOf(const Slot &slot)
{
    return *addressedDrivers[unsigned(slot.family)];
}

void release(Slot &slot)
{
    driverOf(slot).destroy(slot.device);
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

    empty->device = addressedDrivers[unsigned(source.family)]->create(lease);
    if (!empty->device)
        return nullptr;
    empty->family = source.family;
    empty->controller = static_cast<uint8_t>(source.controller);
    empty->address = lease.address();
    return empty;
}

InitOutcome ensureReady(Slot &slot, const I2cVendorLease &lease, uint32_t generation)
{
    if (slot.generation == generation)
        return InitOutcome::Succeeded;

    slot.generation = 0;
    if (!driverOf(slot).begin(slot.device, lease)) {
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

    const auto result = driverOf(*slot).read(reading, slot->device, source.controller, lease);
    if (result == ReadOutcome::Restart) {
        slot->generation = 0;
        ensureReady(*slot, lease, generation);
    }
    return result == ReadOutcome::Succeeded;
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
