/*
  Minimal IP5306 power management IC driver using the approved I2C device.
*/

#include "ip5306.h"
#include "board/profile.h"

#if FW_HAS_IP5306

#include <Arduino.h>

namespace {

using fw::bus::I2cDevice;
using fw::bus::I2cTransaction;

I2cDevice pmuDevice;
constexpr uint32_t busTimeoutMs = 200;

bool setBoostOutputEnable(I2cTransaction &transaction, bool en)
{
    uint8_t value = 0;
    if (!transaction.readRegs(IP5306_REG_SYS_CTL0, &value, 1))
        return false;

    uint8_t out = en ? (value | IP5306_SYS_CTL0_BOOST_OUTPUT_EN)
                     : (value & ~IP5306_SYS_CTL0_BOOST_OUTPUT_EN);
    if (out == value)
        return true;
    return transaction.writeRegs(IP5306_REG_SYS_CTL0, &out, 1);
}

} // namespace

bool ip5306ReadRegister(uint8_t reg, uint8_t &value)
{
    I2cTransaction transaction(pmuDevice, busTimeoutMs);
    return transaction.readRegs(reg, &value, 1);
}

bool ip5306WriteRegister(uint8_t reg, uint8_t value)
{
    I2cTransaction transaction(pmuDevice, busTimeoutMs);
    return transaction.writeRegs(reg, &value, 1);
}

bool ip5306IsPresent()
{
    uint8_t value = 0;
    return ip5306ReadRegister(IP5306_REG_SYS_CTL0, value);
}

bool ip5306SetBoostOutputEnable(bool en)
{
    I2cTransaction transaction(pmuDevice, busTimeoutMs);
    return setBoostOutputEnable(transaction, en);
}

bool ip5306Begin(I2cDevice device)
{
    pmuDevice = device;

    bool found = false;
    bool ready = false;
    {
        I2cTransaction transaction(pmuDevice, busTimeoutMs);
        uint8_t value = 0;
        found = transaction.readRegs(IP5306_REG_SYS_CTL0, &value, 1);
        if (found)
            ready = setBoostOutputEnable(transaction, true);
    }

    if (!found)
    {
        log_e("IP5306 not found on I2C bus");
        return false;
    }

    if (!ready)
    {
        log_e("IP5306 boost output enable failed");
        return false;
    }

    log_d("IP5306 ready, low-load shutdown disabled");
    return true;
}

#endif // FW_HAS_IP5306
