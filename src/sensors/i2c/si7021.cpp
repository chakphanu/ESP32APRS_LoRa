#include "si7021.h"
#include "../devices.h"
#include "../i2c_binding.h"
#include <Arduino.h>
#include <Adafruit_Si7021.h>
#include <new>

namespace fw::sensor::si7021 {
namespace {

// One instance per controller, retained for the lifetime of this boot.
class Si7021Driver {
public:
    constexpr Si7021Driver() = default;
    Si7021Driver(const Si7021Driver &) = delete;
    Si7021Driver &operator=(const Si7021Driver &) = delete;

    void invalidate() { generation_ = 0; }
    InitOutcome ensureReady(const bus::I2cVendorLease &lease);
    bool read(const Reading &reading, const bus::I2cVendorLease &lease);

private:
    Adafruit_Si7021 *node_ = nullptr;
    uint32_t generation_ = 0;
};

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
        bool applied;
        switch (reading.inputs.sensor[i].type) {
        case SENSOR_TEMPERATURE: applied = reading.publish(i, Measured::celsius(node_->readTemperature())); break;
        case SENSOR_HUMIDITY: applied = reading.publish(i, Measured::relativeHumidity(node_->readHumidity())); break;
        default: continue;
        }
        if (i == reading.trigger()) triggerSucceeded = applied;
    }
    return triggerSucceeded;
}

// The worker retains each driver on its original controller.
Si7021Driver drivers[SOC_I2C_NUM];

bool validController(int controller)
{
    return controller >= 0 && controller < SOC_I2C_NUM;
}

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source)
{
    if (!validController(source.controller))
        return InitOutcome::Attempted;
    bus::I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    const auto outcome = drivers[source.controller].ensureReady(lease);
    if (outcome == InitOutcome::Failed)
        log_d("Could not initialize I2C sensor on controller %d at 0x%02x",
              source.controller, source.address);
    return outcome;
}

bool read(const Reading &reading, I2cSensorSource source)
{
    if (!validController(source.controller))
        return false;
    bus::I2cVendorLease lease(source.device(reading.inputs), sensorI2cTimeoutMs);
    return drivers[source.controller].read(reading, lease);
}

void invalidate(int controller)
{
    if (validController(controller))
        drivers[controller].invalidate();
}

} // namespace

const I2cDriver driver = {initialize, read, invalidate};

} // namespace fw::sensor::si7021
