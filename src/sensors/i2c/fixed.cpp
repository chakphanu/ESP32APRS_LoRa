#include "fixed.h"
#include "ina219.h"
#include "si7021.h"
#include <Arduino.h>

namespace fw::sensor {
namespace {

using fw::bus::I2cVendorLease;

// The worker retains each fixed-address driver on its original controller.
Si7021Driver siSlots[SOC_I2C_NUM];
Ina219Driver inaSlots[SOC_I2C_NUM];

bool validSource(I2cSensorSource source)
{
    return isFixedI2c(source.driver) && source.controller >= 0 &&
           source.controller < SOC_I2C_NUM;
}

bool retained(const SensorInputs &inputs, I2cDriver driver, int controller)
{
    if (!(controller == 0 ? inputs.i2c_enable : inputs.i2c1_enable))
        return false;
    for (const auto &row : inputs.sensor) {
        if (!row.enable) continue;
        const auto source = i2cSensorSource(row);
        if (source.driver == driver && source.controller == controller)
            return true;
    }
    return false;
}

} // namespace

InitOutcome initializeFixedI2c(const SensorInputs &inputs, I2cSensorSource source)
{
    if (!validSource(source))
        return InitOutcome::Attempted;
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    const auto outcome = source.driver == I2cDriver::Si ?
        siSlots[source.controller].ensureReady(lease) :
        inaSlots[source.controller].ensureReady(lease);
    if (outcome == InitOutcome::Failed)
        log_d("Could not initialize I2C sensor on controller %d at 0x%02x",
              source.controller, source.address);
    return outcome;
}

bool readFixedI2c(const Reading &reading, I2cSensorSource source)
{
    if (!validSource(source))
        return false;
    I2cVendorLease lease(source.device(reading.inputs), sensorI2cTimeoutMs);
    return source.driver == I2cDriver::Si ?
        siSlots[source.controller].read(reading, lease) :
        inaSlots[source.controller].read(reading, lease);
}

void syncFixedI2c(const SensorInputs &inputs)
{
    for (int controller = 0; controller < SOC_I2C_NUM; ++controller) {
        if (!retained(inputs, I2cDriver::Si, controller))
            siSlots[controller].invalidate();
        if (!retained(inputs, I2cDriver::Ina, controller))
            inaSlots[controller].invalidate();
    }
}

void invalidateFixedI2c()
{
    for (auto &slot : siSlots)
        slot.invalidate();
    for (auto &slot : inaSlots)
        slot.invalidate();
}

} // namespace fw::sensor
