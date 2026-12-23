#include "board/i2c_recovery.h"
#include "app/power_activity.h"
#include "board/profile.h"
#include "board/power_state.h"
#include "bus/i2c.h"
#include "display/present.h"
#include "display/runtime.h"

#include "ip5306.h"

namespace fw::board {
namespace {

using bus::I2cStatus;

constexpr int pmuController = profile.pmu.bus;
constexpr int controllerCount = 2;
constexpr uint8_t maxAttempts = 3;

// Owned by the loop. Store only the retry budget and outstanding wake check;
// controller readiness and the approved mapping belong to the bus owner.
struct Recovery {
    uint8_t failures = 0;
    bool verifyPending = false;
};
Recovery recovery[controllerCount]{};

// What a recovered bus still owes to the display and to the boost converter.
// Stays zero without an OLED or an IP5306.
uint8_t displayAttempts = 0;
uint8_t boostAttempts = 0;

void scheduleDisplayRestore()
{
    if constexpr (display::oled)
        displayAttempts = maxAttempts;
}
bool displayRestorePending() { return display::oled && displayAttempts != 0; }
void restoreDisplay()
{
    if constexpr (display::oled) {
        if (displayAttempts)
            displayAttempts = restoreOled() ? 0 : displayAttempts - 1;
    }
}

void scheduleBoostRestore()
{
    if constexpr (hasIp5306)
        boostAttempts = maxAttempts;
}
bool boostRestorePending() { return hasIp5306 && boostAttempts != 0; }
void restoreBoost()
{
    // The driver retains the boot-approved IP5306 binding and updates only
    // the boost-output enable bit, skipping an already enabled register.
    if constexpr (hasIp5306) {
        if (boostAttempts)
            boostAttempts = ip5306SetBoostOutputEnable(true) ? 0 : boostAttempts - 1;
    }
}

bool needsRecovery(I2cStatus status)
{
    return status == I2cStatus::RecoveryRequired ||
           status == I2cStatus::HardwareUnverified ||
           status == I2cStatus::BusLost ||
           status == I2cStatus::BeginFailed;
}

void scheduleDeviceRestore(int controller)
{
    if (controller != 0)
        return;
    scheduleDisplayRestore();
    scheduleBoostRestore();
}

void checkController(int controller)
{
    auto &retry = recovery[controller];
    const auto status = bus::i2cRecoveryStatus(controller);
    if (status == I2cStatus::Ready && !retry.verifyPending) {
        retry.failures = 0;
        return;
    }

    const bool fault = needsRecovery(status);
    if ((!fault && status != I2cStatus::Ready) || retry.failures >= maxAttempts)
        return;

    // The owner rechecks hardware while claiming the mutex. A healthy mapping
    // remains running, and a running unverified master cannot be restarted.
    const auto result = bus::recoverI2c(controller, 0);
    if (result == I2cStatus::Ready) {
        if (fault)
            scheduleDeviceRestore(controller);
        retry = {};
    } else if (needsRecovery(result) || result == I2cStatus::PinConflict) {
        ++retry.failures;
        retry.verifyPending = false;
    }
    // If the claim was busy, keep the budget and outstanding wake check.
}

} // namespace

void noteDisplayPowerOff()
{
    if constexpr (display::oled) {
        invalidateOledPower();
        scheduleDisplayRestore();
    } else if constexpr (display::st7735) {
        invalidateTftPower(); // It has no bus to wait for.
    }
}

void verifyI2cAfterWake()
{
    // A new power transition permits a new bounded recovery episode.
    for (auto &retry : recovery)
        retry = {0, true};
    if (pmuController >= 0)
        checkController(pmuController);
}

void verifyI2cAfterSettle()
{
    for (int controller = 0; controller < controllerCount; ++controller) {
        if (controller != pmuController)
            checkController(controller);
    }
}

void restoreI2cDevices()
{
    const bool pending = displayRestorePending() || boostRestorePending();
    if (!pending || !pwr_status || bus::i2cRecoveryStatus(0) != I2cStatus::Ready)
        return;

    restoreDisplay();
    restoreBoost();
}

void serviceI2cRecovery()
{
    const bool peripheralsPowered = pwr_status && !power::isPowerSaving();
    for (int controller = 0; controller < controllerCount; ++controller) {
        if (peripheralsPowered || controller == pmuController)
            checkController(controller);
    }

    if (peripheralsPowered)
        restoreI2cDevices();
}

} // namespace fw::board
