#include "ina219.h"
#include <Arduino.h>
#include <Adafruit_INA219.h>
#include <new>

namespace fw::sensor {

InitOutcome Ina219Driver::ensureReady(const bus::I2cVendorLease &lease)
{
    const uint32_t generation = lease.generation();
    if (!generation)
        return InitOutcome::Attempted;
    if (generation_ == generation)
        return InitOutcome::Succeeded;
    generation_ = 0;
    if (!node_)
        node_ = new (std::nothrow) Adafruit_INA219();
    if (!node_)
        return InitOutcome::Attempted;
    if (!node_->begin(lease.wire()) || !node_->success())
        return InitOutcome::Failed;
    node_->setCalibration_32V_2A();
    if (!node_->success())
        return InitOutcome::Failed;
    generation_ = generation;
    return InitOutcome::Succeeded;
}

bool Ina219Driver::read(const Reading &reading, const bus::I2cVendorLease &lease)
{
    if (ensureReady(lease) != InitOutcome::Succeeded)
        return false;
    if (!node_->success()) {
        // Preserve recovery of an already initialized chip without publishing
        // a sample during this transaction. The core schedules the retry.
        generation_ = 0;
        ensureReady(lease);
        log_d("INA219 Restart boot");
        return false;
    }

    bool triggerSucceeded = !reading.accepts(reading.trigger());
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        if (!reading.accepts(i)) continue;
        Measured value = Measured::count(0);
        switch (reading.inputs.sensor[i].type) {
        case SENSOR_VOLTAGE: value = Measured::volt(node_->getBusVoltage_V()); break;
        case SENSOR_CURRENT: value = Measured::milliampere(node_->getCurrent_mA()); break;
        case SENSOR_POWER: value = Measured::milliwatt(node_->getPower_mW()); break;
        default: continue;
        }
        // Vendor success() describes the last operation. Check it before
        // consuming the return value or issuing a different getter.
        if (!node_->success()) {
            reading.fail(i);
            continue;
        }
        const bool applied = reading.publish(i, value);
        if (i == reading.trigger()) triggerSucceeded = applied;
    }
    // A failed final getter has already been handled per row. Require a
    // fresh initialization at the next due read, so recovery need not spend
    // a second retry interval just discovering the known failure.
    if (!node_->success())
        generation_ = 0;
    return triggerSucceeded;
}

} // namespace fw::sensor
