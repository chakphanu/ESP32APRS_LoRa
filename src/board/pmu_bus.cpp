#include "board/pmu_bus.h"
#include "board/profile.h"

#if FW_HAS_AXP152 || FW_HAS_AXP2101
#include "board/pmu.h"

namespace fw::board {

fw::bus::I2cDevice pmuDevice()
{
#if FW_HAS_AXP152
    constexpr int address = AXP152_SLAVE_ADDRESS;
#else
    constexpr int address = AXP2101_SLAVE_ADDRESS;
#endif
    return fw::bus::I2cDevice::power(profile.pmu.bus, address);
}

bool readPmuBattery(uint16_t *millivolts, int *percent)
{
    if (!pmuOnline())
        return false;
    const fw::bus::I2cVendorLease lease(pmuDevice(), 500);
    if (!lease)
        return false;
    if (millivolts)
        *millivolts = PMU.getBattVoltage();
    if (percent)
        *percent = PMU.getBatteryPercent();
    return true;
}

} // namespace fw::board
#endif
