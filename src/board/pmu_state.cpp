#include "board/pmu_state.h"
#include "board/profile.h"

#if FW_HAS_AXP152 || FW_HAS_AXP2101
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include <Arduino.h>
#include <driver/gpio.h>

namespace fw::board {

#if FW_HAS_AXP2101
PmuCheck checkPmu(bool checkCharging)
{
    bool charging = false;
    {
        if (!pmuOnline())
            return PmuCheck::Unavailable;
        const fw::bus::I2cVendorLease lease(pmuDevice(), 0);
        if (!lease)
            return PmuCheck::Unavailable;
        // isCharging() collapses a failed STATUS2 read to false.
        // Only a valid register value can authorize a power transition.
        const int status = PMU.readRegister(XPOWERS_AXP2101_STATUS2);
        if (status < 0)
            return PmuCheck::Unavailable;
        charging = checkCharging && (status >> 5) == 0x01;
    }
    return charging ? PmuCheck::Charging : PmuCheck::Allowed;
}

// The PMU holds its pin low from its first event until somebody clears it. An old event
// must not end every sleep at once.
void armPmuWake()
{
    {
        const fw::bus::I2cVendorLease lease(pmuDevice(), 0);
        if (lease)
            PMU.clearIrqStatus();
    }
    constexpr auto irq = static_cast<gpio_num_t>(profile.pmu.irq);
    if (digitalRead(irq) == HIGH)
        gpio_wakeup_enable(irq, GPIO_INTR_LOW_LEVEL);
    else
        gpio_wakeup_disable(irq);
}
#else
PmuCheck checkPmu(bool)
{
    // Only an explicit GPIO-only boot fallback or a prepared PMU can
    // admit a rail transition.
    if (!powerControlReady())
        return PmuCheck::Unavailable;
    if (pmuOnline())
    {
        const fw::bus::I2cVendorLease lease(pmuDevice(), 0);
        if (!lease)
            return PmuCheck::Unavailable;
    }
    return PmuCheck::Allowed;
}
#endif

} // namespace fw::board
#endif
