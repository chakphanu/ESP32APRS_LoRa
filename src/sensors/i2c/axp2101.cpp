#include "axp2101.h"

#if FW_BOARD_HAS_AXP2101
#include "../devices.h"
#include "board/pmu_bus.h"

namespace fw::sensor {

bool readAxp2101Battery(const Reading &reading)
{
    const int trigger = reading.trigger();
    if (!reading.canSample(trigger) || !axp2101BatteryRow(reading.inputs.sensor[trigger]))
        return false;

    uint16_t targets = 0;
    bool wantVoltage = false;
    bool wantPercent = false;
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        const auto &row = reading.inputs.sensor[i];
        if (!reading.canSample(i) || !axp2101BatteryRow(row))
            continue;
        targets |= uint16_t{1} << i;
        if (row.type == SENSOR_BAT_VOLTAGE)
            wantVoltage = true;
        else
            wantPercent = true;
    }

    // The board owns the PMU address and controller. Both requested fields
    // share one lease, which is released before the rows receive results.
    uint16_t millivolts = 0;
    int percent = -1;
    const bool measured = board::readPmuBattery(wantVoltage ? &millivolts : nullptr,
                                                wantPercent ? &percent : nullptr);
    const float voltage = double(millivolts) / 1000;
    bool triggerSucceeded = false;
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (!(targets & (uint16_t{1} << i)))
            continue;

        const bool isVoltage = reading.inputs.sensor[i].type == SENSOR_BAT_VOLTAGE;
        const bool valid = measured && (isVoltage ? millivolts > 0 : percent >= 0 && percent <= 100);
        if (!valid)
        {
            reading.fail(i);
            continue;
        }

        const bool sampled = reading.sample(i, isVoltage ? double(voltage) : double(percent));
        if (i == trigger)
            triggerSucceeded = sampled;
    }
    return triggerSucceeded;
}

} // namespace fw::sensor
#endif
