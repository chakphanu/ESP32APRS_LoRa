#include "board/i2c_recovery.h"
#include "board/display_supply.h"
#include "app/power_activity.h"
#include "board/power_state.h"
#include "bus/i2c.h"
#include "pmu_pins.h"

#if defined OLED || defined ST7735_160x80
#include "display/runtime.h"
#endif
#if defined(APRS_LORA_HT) && defined(IP5306)
#include "ip5306.h"
#endif

namespace fw::board {
namespace {

using bus::I2cStatus;

#ifdef PMU_I2C_CONTROLLER
constexpr int pmuController = PMU_I2C_CONTROLLER;
#else
constexpr int pmuController = -1;
#endif
constexpr int controllerCount = 2;
constexpr uint8_t maxAttempts = 3;

// Owned by the loop. Store only the retry budget and outstanding wake check;
// controller readiness and the approved mapping belong to the bus owner.
struct Recovery {
    uint8_t failures = 0;
    bool verifyPending = false;
};
Recovery recovery[controllerCount]{};

#ifdef OLED
uint8_t displayAttempts = 0;
#endif
#if defined(APRS_LORA_HT) && defined(IP5306)
uint8_t boostAttempts = 0;
#endif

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
#ifdef OLED
    displayAttempts = maxAttempts;
#endif
#if defined(APRS_LORA_HT) && defined(IP5306)
    boostAttempts = maxAttempts;
#endif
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
#ifdef OLED
    invalidateOledPower();
    displayAttempts = maxAttempts;
#elif defined ST7735_160x80
    invalidateTftPower(); // It has no bus to wait for.
#endif
}

void noteDisplayRailOff()
{
    if (displaySupply(-1) == DisplaySupply::PmuRail)
        noteDisplayPowerOff();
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
    bool pending = false;
#ifdef OLED
    pending |= displayAttempts != 0;
#endif
#if defined(APRS_LORA_HT) && defined(IP5306)
    pending |= boostAttempts != 0;
#endif

    if (!pending || !pwr_status || bus::i2cRecoveryStatus(0) != I2cStatus::Ready)
        return;

#ifdef OLED
    if (displayAttempts)
        displayAttempts = restoreOled() ? 0 : displayAttempts - 1;
#endif
#if defined(APRS_LORA_HT) && defined(IP5306)
    // The driver retains the boot-approved IP5306 binding and updates only
    // the boost-output enable bit, skipping an already enabled register.
    if (boostAttempts)
        boostAttempts = ip5306SetBoostOutputEnable(true) ? 0 : boostAttempts - 1;
#endif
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
