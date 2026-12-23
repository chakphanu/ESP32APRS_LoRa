#include "board/pmu_bus.h"
#include "board/profile.h"

#if FW_HAS_AXP152 || FW_HAS_AXP2101
#include <Arduino.h>
#include "board/pmu.h"
#include "bus/i2c.h"

namespace fw::board {

#if FW_HAS_AXP152
constexpr int pmuAddress = AXP152_SLAVE_ADDRESS;
#else
constexpr int pmuAddress = AXP2101_SLAVE_ADDRESS;
#endif

fw::bus::I2cStatus approvePmuBus()
{
    const auto status = fw::bus::approveI2c(profile.pmu.bus, true, pmuI2c.sda, pmuI2c.scl, 100000);
    if (status != fw::bus::I2cStatus::Ready)
        log_e("PMU I2C approval failed (%d)", static_cast<int>(status));
    return status;
}

fw::bus::I2cDevice pmuDevice()
{
    return fw::bus::I2cDevice::power(profile.pmu.bus, pmuAddress);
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
