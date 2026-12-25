// The AXP152: its object, its state, its setup at the start and the rails that it switches.
#include <Arduino.h>
#include "main.h"
#include "board/bus_pins.h"
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include "board/pmu_switched.h"
#include "board/power.h"
#include "board/power_state.h"
#include "board/profile.h"
#include <Wire.h>

XPowersAXP152 PMU;

namespace {

enum class PmuAvailability : uint8_t {
    Unknown, UnavailableAtBoot, Missing, Incomplete, Prepared, Online
};
PmuAvailability pmuAvailability = PmuAvailability::Unknown;

bool recoverPmuAtBoot(fw::bus::I2cStatus status, bool &retryAvailable)
{
    using fw::bus::I2cStatus;
    if (!retryAvailable ||
        (status != I2cStatus::BeginFailed && status != I2cStatus::BusLost &&
         status != I2cStatus::RecoveryRequired))
        return false;

    retryAvailable = false;
    const auto recovered = fw::bus::recoverI2c(fw::board::profile.pmu.bus, 500);
    if (recovered != I2cStatus::Ready)
        log_e("PMU boot I2C recovery failed (%d)", static_cast<int>(recovered));
    return recovered == I2cStatus::Ready;
}

// At most one controller restart in setup, and one in the first PowerOn.
// A successful lease spans the full driver operation, with no software delay.
template<class Operation>
bool withPmuLease(bool &retryAvailable, Operation operation)
{
    fw::bus::I2cStatus status;
    {
        const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 500);
        if (lease)
            return operation(lease);
        status = lease.status();
    }
    if (!recoverPmuAtBoot(status, retryAvailable))
        return false;

    const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 500);
    return lease && operation(lease);
}

bool failNaws4Setup(PmuAvailability failure, const char *stage)
{
    pmuAvailability = failure;
    pwr_status = false;
    if (failure == PmuAvailability::UnavailableAtBoot)
        log_e("PMU unavailable before probe at %s; using GPIO-only power this boot", stage);
    else
        log_e("PMU setup incomplete at %s; power state not ready", stage);
    return false;
}
constexpr bool (XPowersAXP152::*switchedRails[])() = {
    &XPowersAXP152::enableLDO0,  // RS485 power
    &XPowersAXP152::enableDLDO2, // RS485 module
    &XPowersAXP152::enableDLDO1, // Gyro sensor
    &XPowersAXP152::enableALDO1, // Pyranometer sensor
    &XPowersAXP152::enableALDO2  // Anemometer sensor
};

} // namespace

bool fw::board::pmuOnline()
{
    return pmuAvailability == PmuAvailability::Prepared ||
           pmuAvailability == PmuAvailability::Online;
}

bool fw::board::powerControlReady()
{
    return pmuOnline() ||
           pmuAvailability == PmuAvailability::Missing ||
           pmuAvailability == PmuAvailability::UnavailableAtBoot;
}

bool setupPower()
{
    bool retryAvailable = true;
    pmuAvailability = PmuAvailability::Unknown;
    const auto status = fw::board::approvePmuBus();
    if (status != fw::bus::I2cStatus::Ready && !recoverPmuAtBoot(status, retryAvailable))
        return failNaws4Setup(PmuAvailability::UnavailableAtBoot, "approval");

    delay(10);
    byte error = 0;
    if (!withPmuLease(retryAvailable, [&](const fw::bus::I2cVendorLease &lease) {
        lease.wire()->beginTransmission(lease.address());
        error = lease.wire()->endTransmission();
        return true;
    }))
        return failNaws4Setup(PmuAvailability::UnavailableAtBoot, "probe lease");

    pmuAvailability = PmuAvailability::Incomplete;
    if (error != 0 && fw::board::radioUsesPin(fw::board::profile.pmuReset))
        log_e("AXP152 does not answer; no power cycle, a radio is on its reset pin");
    else if (error != 0)
    {
        pinMode(fw::board::profile.pmuReset, OUTPUT);
        log_d("AXP152 Power OFF");
        digitalWrite(fw::board::profile.pmuReset, LOW);
        delay(7000);
        digitalWrite(fw::board::profile.pmuReset, HIGH);
        delay(1000);
        log_d("AXP152 Power ON");
        digitalWrite(fw::board::profile.pmuReset, LOW);
        delay(1000);
        digitalWrite(fw::board::profile.pmuReset, HIGH);
    }

    bool chipInitialized = false;
    if (!withPmuLease(retryAvailable, [&](const fw::bus::I2cVendorLease &lease) {
        chipInitialized = PMU.begin(*lease.wire(), lease.address(), fw::board::pmuI2c.sda, fw::board::pmuI2c.scl);
        return true;
    }))
        return failNaws4Setup(PmuAvailability::Incomplete, "chip initialization lease");
    if (!chipInitialized)
    {
        pmuAvailability = PmuAvailability::Missing;
        pwr_status = false;
        log_d("PMU is not online; using GPIO-only power this boot");
        return false;
    }

    delay(1000);
    if (!withPmuLease(retryAvailable, [](const fw::bus::I2cVendorLease &) {
        if (PMU.writeRegister(0x32, 0b00000100) != 0 || // Power off
            PMU.writeRegister(0x36, 0) != 0 ||          // PEK parameter
            PMU.writeRegister(0x93, 0b00001001) != 0 || // GPIO3
            !PMU.setSysPowerDownVoltage(2600) ||
            !PMU.setDC1Voltage(3300) ||
            !PMU.enableDC1() ||
            !PMU.setDC3Voltage(3500) || // VRF_V
            !PMU.enableDC3() ||
            !PMU.setDC4Voltage(3500) || // VRF_U
            !PMU.enableDC4() ||
            !PMU.setALDO1Voltage(3000) ||
            !PMU.enableALDO1() ||
            !PMU.setALDO2Voltage(3300) ||
            !PMU.enableALDO2() ||
            !PMU.setDLDO1Voltage(3300) ||
            !PMU.enableDLDO1() ||
            !PMU.setDLDO2Voltage(3300) ||
            !PMU.enableDLDO2() ||
            PMU.writeRegister(0x90, 0b00000001) != 0 || // GPIO0 GSM_PWR
            PMU.writeRegister(0x91, 0b00000011) != 0 || // GPIO1
            PMU.writeRegister(0x92, 0b00000011) != 0 || // GPIO2
            PMU.writeRegister(0x81, 0) != 0 ||
            PMU.writeRegister(0x36, 0b00001000) != 0 || // PEK parameter
            PMU.writeRegister(0x28, 0xFF) != 0)
            return false;

        // Keep the legacy request. XPowers rejects 5000 mV for LDO0
        // before I2C, so its known return value is not a bus failure.
        (void)PMU.setLDO0Voltage(5000);
        return PMU.enableLDO0();
    }))
        return failNaws4Setup(PmuAvailability::Incomplete, "rail configuration");

    delay(200);
    if (!withPmuLease(retryAvailable, [](const fw::bus::I2cVendorLease &) {
        log_d("DCDC=======================================================================");
        log_d("DC1  : %s   Voltage:%u mV \n", PMU.isEnableDC1() ? "+" : "-", PMU.getDC1Voltage());
        log_d("DC3  : %s   Voltage:%u mV \n", PMU.isEnableDC3() ? "+" : "-", PMU.getDC3Voltage());
        log_d("DC4  : %s   Voltage:%u mV \n", PMU.isEnableDC4() ? "+" : "-", PMU.getDC4Voltage());
        log_d("ALDO=======================================================================");
        log_d("ALDO1: %s   Voltage:%u mV\n", PMU.isEnableALDO1() ? "+" : "-", PMU.getALDO1Voltage());
        log_d("ALDO2: %s   Voltage:%u mV\n", PMU.isEnableALDO2() ? "+" : "-", PMU.getALDO2Voltage());
        log_d("LDO0 : %s   Voltage:%u mV\n", PMU.isEnableLDO0() ? "+" : "-", PMU.getLDO0Voltage());
        log_d("BLDO=======================================================================");
        log_d("BLDO1: %s   Voltage:%u mV\n", PMU.isEnableDLDO1() ? "+" : "-", PMU.getDLDO1Voltage());
        log_d("BLDO2: %s   Voltage:%u mV\n", PMU.isEnableDLDO2() ? "+" : "-", PMU.getDLDO2Voltage());
        log_d("===========================================================================");
        return true;
    }))
        return failNaws4Setup(PmuAvailability::Incomplete, "diagnostics lease");

    pmuAvailability = PmuAvailability::Prepared;
    log_d("PMU is online");
    return true;
}
// False: the rails are not on, and pwr_status says so.
bool fw::board::enableSwitchedRails()
{
    if (fw::board::pmuOnline())
    {
        bool retryAvailable = pmuAvailability == PmuAvailability::Prepared;
        pmuAvailability = PmuAvailability::Online; // Consume the boot-only recovery opportunity.
        if (!withPmuLease(retryAvailable, [](const fw::bus::I2cVendorLease &) {
            for (auto rail : switchedRails)
                if (!(PMU.*rail)())
                    return false;
            return true;
        }))
        {
            pwr_status = false;
            log_e("PowerOn PMU operation failed");
            return false;
        }
    }
    else if (!fw::board::powerControlReady())
    {
        pwr_status = false;
        log_e("PowerOn PMU setup incomplete");
        return false;
    }
    return true;
}

bool fw::board::restoreSwitchedRails(uint8_t &nextRail)
{
    if (!fw::board::powerControlReady())
        return false;
    if (fw::board::pmuOnline() && nextRail < sizeof(switchedRails) / sizeof(switchedRails[0]))
    {
        const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 500);
        if (!lease)
            return false;
        while (nextRail < sizeof(switchedRails) / sizeof(switchedRails[0]))
        {
            if (!(PMU.*switchedRails[nextRail])())
                return false;
            ++nextRail;
        }
    }
    return true;
}
bool fw::board::cutSwitchedRails()
{
    if (!fw::board::powerControlReady())
        return false;
    if (fw::board::pmuOnline())
    {
        const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 500);
        if (!lease)
            return false;
        return PMU.disableLDO0() &&  // RS485 power
               PMU.disableDLDO2() && // RS485 module
               PMU.disableDLDO1() && // Gyro sensor
               PMU.disableALDO1() && // Pyranometer sensor
               PMU.disableALDO2();   // Anemometer sensor
    }
    return true;
}
