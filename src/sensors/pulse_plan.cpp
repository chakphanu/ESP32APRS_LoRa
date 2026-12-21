#include "pulse.h"

namespace fw::sensor {

PulsePlan planPulses(const SensorInputs &inputs)
{
    PulsePlan plan;
    bool invalid[2]{};
    uint64_t excluded = inputs.controlPins;
    if (inputs.serial.modbusChannel > 0 && inputs.modbus_de_gpio >= 0 &&
        inputs.modbus_de_gpio < 64)
        excluded |= uint64_t{1} << inputs.modbus_de_gpio;

    for (unsigned row = 0; row < SENSOR_NUMBER; ++row) {
        const auto &sensor = inputs.sensor[row];
        if (!sensor.enable || (sensor.port != PORT_CNT_0 && sensor.port != PORT_CNT_1))
            continue;
        const unsigned channel = sensor.port == PORT_CNT_0 ? 0 : 1;
        plan.rows[channel] |= uint16_t{1} << row;
        if (sensor.type == SENSOR_RAIN)
            plan.rainRows |= uint16_t{1} << row;
        if (sensor.address >= 64)
            invalid[channel] = true;
        else
            plan.pins[channel] |= uint64_t{1} << sensor.address;
    }

    // A pin has one rising-edge callback. Do not let the last configured
    // row take a pin from the other channel or report a partial total.
    excluded |= plan.pins[0] & plan.pins[1];
    for (unsigned channel = 0; channel < 2; ++channel) {
        if (invalid[channel] || (plan.pins[channel] & excluded))
            plan.pins[channel] = 0;
    }
    return plan;
}

} // namespace fw::sensor
