#include <Arduino.h>
#include "board/bus_pins.h"
#include "board/i2c.h"
#include "board/profile.h"
#include "config.h"
#include "bus_pins_internal.h"

#if FW_HAS_IP5306
#include "ip5306.h"
#endif

namespace {

using fw::bus::I2cStatus;
using fw::bus::I2cDevice;
using fw::bus::I2cLease;
using namespace fw::board::detail;

// The mapping that the display uses, as the start approved it.
#ifdef OLED
int8_t displaySda = -1;
int8_t displayScl = -1;
#endif

I2cStatus approveBootBus(int controller, bool enabled, int sda, int scl, uint32_t clockHz)
{
    if (!enabled)
        return I2cStatus::Disabled;
    if (reservedI2cPair(controller, sda, scl))
        return I2cStatus::PinConflict;

    if (controller == fw::board::profile.pmu.bus) {
        // PMU setup already approved its fixed bus before loading settings.
        // Check the requested mapping without restarting that controller.
        uint32_t startupClock = 0;
        I2cStatus status;
        {
            I2cLease lease(controller, 0, enabled, sda, scl);
            status = lease.status();
            if (lease)
                startupClock = lease.startupClockHz();
        }
        if (status == I2cStatus::Ready && startupClock != clockHz)
            log_d("I2C%d retains PMU startup clock %lu Hz (requested %lu Hz)",
                  controller, static_cast<unsigned long>(startupClock),
                  static_cast<unsigned long>(clockHz));
        return status;
    }

    return fw::bus::approveI2c(controller, enabled, sda, scl, clockHz);
}

void reportStatus(int controller, I2cStatus status)
{
    if (status != I2cStatus::Ready && status != I2cStatus::Disabled)
        log_e("I2C%d unavailable at boot (status %u)", controller, static_cast<unsigned>(status));
}

#if defined(OLED) || FW_HAS_IP5306
bool hasBootMapping(I2cStatus status, int sda, int scl)
{
    // A pin claim can prevent startup after the owner has reserved the
    // requested pair. Distinguish that case from a rejected mapping.
    if (status == I2cStatus::PinConflict &&
        !reservedI2cPair(0, sda, scl)) {
        I2cLease lease(0, 0, true, sda, scl);
        status = lease.status();
    }

    // A reserved mapping can become usable after an explicit owner recovery.
    // The device lease still has to verify readiness on every acquisition.
    return status == I2cStatus::Ready || status == I2cStatus::BeginFailed ||
           status == I2cStatus::RecoveryRequired || status == I2cStatus::BusLost ||
           status == I2cStatus::HardwareUnverified;
}
#endif

#ifdef OLED
void keepDisplayMapping(I2cStatus status, int sda, int scl)
{
    if (config.oled_enable && hasBootMapping(status, sda, scl)) {
        displaySda = static_cast<int8_t>(sda);
        displayScl = static_cast<int8_t>(scl);
    }
}
#else
void keepDisplayMapping(I2cStatus, int, int) {}
#endif

#if FW_HAS_IP5306
// The chip is on the pins of the profile. An unrelated user-configured I2C
// mapping must not receive power-management writes.
void startBoost(I2cStatus status, int sda, int scl)
{
    I2cDevice device;
    constexpr fw::board::I2c wired = fw::board::profile.i2c;
    if (sda == wired.sda && scl == wired.scl && hasBootMapping(status, sda, scl))
        device = I2cDevice::approved(0, IP5306_I2C_ADDRESS);
    ip5306Begin(device);
}
#else
void startBoost(I2cStatus, int, int) {}
#endif

} // namespace

void initPrimaryI2c()
{
    fw::board::captureBootAdcExclusions();

    int sda = config.i2c_sda_pin;
    int scl = config.i2c_sck_pin;
    if (sda == -1)
        sda = fw::board::profile.unsetI2c.sda;
    if (scl == -1)
        scl = fw::board::profile.unsetI2c.scl;

    const auto status = approveBootBus(0, fw::board::primaryI2cEnabled(config.i2c_enable, config.oled_enable), sda, scl, config.i2c_freq);
    reportStatus(0, status);

    keepDisplayMapping(status, sda, scl);
    startBoost(status, sda, scl);
}

void initSecondaryI2c()
{
    const auto status = approveBootBus(1, config.i2c1_enable, config.i2c1_sda_pin,
                                      config.i2c1_sck_pin, config.i2c1_freq);
    reportStatus(1, status);
}

#ifdef OLED
fw::bus::I2cDevice fw::board::displayDevice(int address)
{
    // As for the PMU, loopTask may switch the panel off after it has paused the bus.
    return displaySda >= 0 ? I2cDevice::power(0, address) : I2cDevice{};
}
#else
fw::bus::I2cDevice fw::board::displayDevice(int) { return {}; }
#endif
