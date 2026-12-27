#include "ina219.h"
#include "../devices.h"
#include "../i2c_binding.h"
#include <Arduino.h>
#include <Adafruit_INA219.h>
#include <Wire.h>
#include <cstdlib>
#include <new>

namespace fw::sensor {
namespace {

constexpr uint8_t shuntRegister = 1;
constexpr uint8_t busRegister = 2;
constexpr uint16_t conversionReady = 1 << 1; // In the bus register.

bool readRegister(const bus::I2cVendorLease &lease, uint8_t number, uint16_t &value)
{
    auto *wire = lease.wire();
    if (!wire)
        return false;
    wire->beginTransmission(lease.address());
    wire->write(&number, 1);
    if (wire->endTransmission() != 0 ||
        wire->requestFrom(lease.address(), uint8_t(2), uint8_t(true)) != 2)
        return false;
    const int high = wire->read(), low = wire->read();
    value = uint16_t(high << 8 | low);
    return true;
}

// Every register is 0 after a reset, which a short loss of the supply makes, until the
// first conversion is done. One pair of conversions takes about 1.1 ms.
bool readBus(const bus::I2cVendorLease &lease, uint16_t &value)
{
    for (int tries = 0; tries < 5; ++tries)
    {
        if (tries)
            delay(1);
        if (!readRegister(lease, busRegister, value))
            return false;
        if (value & conversionReady)
            return true;
    }
    return false;
}

} // namespace

Ina219Driver::~Ina219Driver()
{
    delete node_;
}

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
    // The binding accepts only rows of a voltage, a current or a power.
    bool wantAny = false, wantCurrent = false;
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        wantAny |= reading.accepts(i);
        wantCurrent |= reading.accepts(i) && reading.inputs.sensor[i].type != SENSOR_VOLTAGE;
    }
    if (!wantAny)
        return true;
    // The current comes from the shunt, not from the current register: that one is 0 after a
    // reset until somebody writes the calibration. The power register has no sign.
    uint16_t bus = 0, shunt = 0;
    const bool busRead = readBus(lease, bus);
    const bool shuntRead = busRead && wantCurrent && readRegister(lease, shuntRegister, shunt);
    if (!busRead || (wantCurrent && !shuntRead))
        generation_ = 0; // Set the chip up again before the next read.
    const double volts = (bus >> 3) * 4 / 1000.0;
    const double amperes = int16_t(shunt) / 10000.0; // 10 uV a step at 0.1 ohm.
    const bool full = std::abs(int16_t(shunt)) >= 32000; // 320 mV, so 3.2 A.

    bool triggerSucceeded = !reading.accepts(reading.trigger());
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        if (!reading.accepts(i)) continue;
        const auto type = reading.inputs.sensor[i].type;
        if (!(type == SENSOR_VOLTAGE ? busRead : shuntRead)) {
            reading.fail(i);
            continue;
        }
        const bool applied = reading.publish(i, type == SENSOR_VOLTAGE   ? Measured::volt(volts)
                                                : type == SENSOR_CURRENT ? Measured::ampere(amperes).orMore(full)
                                                                         : Measured::watt(volts * amperes).orMore(full));
        if (i == reading.trigger()) triggerSucceeded = applied;
    }
    return triggerSucceeded;
}

namespace ina219 {
namespace {

// The worker retains each driver on its original controller.
Ina219Driver drivers[SOC_I2C_NUM];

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

} // namespace ina219
} // namespace fw::sensor
