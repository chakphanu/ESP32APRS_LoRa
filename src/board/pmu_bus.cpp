#include "board/pmu_bus.h"

#if defined(NAWS4) || defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
#include "board/pmu.h"
#include "pmu_pins.h"

namespace fw::board {

fw::bus::I2cDevice pmuDevice()
{
#ifdef NAWS4
    constexpr int address = AXP152_SLAVE_ADDRESS;
#else
    constexpr int address = AXP2101_SLAVE_ADDRESS;
#endif
    return fw::bus::I2cDevice::power(PMU_I2C_CONTROLLER, address);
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
#elif defined(TTGO_T_Beam_S3_SUPREME_V3)
namespace fw::board {

// This legacy sensor selector has no independent PMU board initialization.
bool readPmuBattery(uint16_t *, int *)
{
    return false;
}

} // namespace fw::board
#endif
