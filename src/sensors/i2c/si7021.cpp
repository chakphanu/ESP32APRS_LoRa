#include "si7021.h"
#include <Arduino.h>
#include <Adafruit_Si7021.h>
#include <cmath>
#include <new>

namespace fw::sensor {

InitOutcome Si7021Driver::ensureReady(const bus::I2cVendorLease &lease)
{
    const uint32_t generation = lease.generation();
    if (!generation)
        return InitOutcome::Attempted;
    if (generation_ == generation)
        return InitOutcome::Succeeded;
    generation_ = 0;
    // Si7021 creates its BusIO device in the constructor and does not
    // release it on destruction. Reuse it after both failed starts and wake.
    if (!node_)
        node_ = new (std::nothrow) Adafruit_Si7021(lease.wire());
    if (!node_)
        return InitOutcome::Attempted;
    if (!node_->begin())
        return InitOutcome::Failed;
    generation_ = generation;
    return InitOutcome::Succeeded;
}

bool Si7021Driver::read(const Reading &reading, const bus::I2cVendorLease &lease)
{
    if (ensureReady(lease) != InitOutcome::Succeeded)
        return false;

    bool triggerSucceeded = !reading.accepts(reading.trigger());
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        if (!reading.accepts(i)) continue;
        float value;
        switch (reading.inputs.sensor[i].type) {
        case SENSOR_TEMPERATURE: value = node_->readTemperature(); break;
        case SENSOR_HUMIDITY: value = node_->readHumidity(); break;
        default: continue;
        }
        if (!std::isfinite(value)) {
            reading.fail(i);
            continue;
        }
        const bool applied = reading.sample(i, value);
        if (i == reading.trigger()) triggerSucceeded = applied;
    }
    return triggerSucceeded;
}

} // namespace fw::sensor
