#include "board/i2c_recovery.h"
#include "bus/i2c.h"
#include "app/power_activity.h"
#include "board/power_state.h"
#include "display/runtime.h"
#include "ip5306.h"

#include <cassert>
#include <cstring>
#include <initializer_list>

namespace {
using fw::bus::I2cStatus;
using namespace fw::board;

constexpr int pmu = TEST_PMU;

struct Bus {
    I2cStatus status = I2cStatus::Ready;
    I2cStatus result = I2cStatus::Ready;
    int checks = 0;
    int recoveries = 0;
};

Bus buses[2];
bool powerSaving = false;
bool gateClosed = false;
[[maybe_unused]] bool displayRestored = true;
[[maybe_unused]] bool boostSet = true;
int displayRestores = 0;
int displayInvalidations = 0;
int boostSets = 0;

void tick(int count = 1)
{
    for (int i = 0; i < count; ++i)
        serviceI2cRecovery();
}

void fail(int controller, I2cStatus result = I2cStatus::BeginFailed)
{
    buses[controller].status = I2cStatus::RecoveryRequired;
    buses[controller].result = result;
}

void expectDevices(int display, int boost)
{
#ifdef OLED
    assert(displayRestores == display);
#else
    (void)display;
    assert(displayRestores == 0);
#endif
#if defined(APRS_LORA_HT) && defined(IP5306)
    assert(boostSets == boost);
#else
    (void)boost;
    assert(boostSets == 0);
#endif
}

void healthy()
{
    tick(10);
    assert(buses[0].recoveries == 0 && buses[1].recoveries == 0);
    expectDevices(0, 0);
}

void unapproved()
{
    for (auto status : {I2cStatus::NotApproved, I2cStatus::Unsupported,
                        I2cStatus::Disabled, I2cStatus::InvalidPins,
                        I2cStatus::MutexUnavailable, I2cStatus::NestedLease,
                        I2cStatus::PinConflict, I2cStatus::Paused}) {
        buses[0].status = status;
        buses[1].status = status;
        tick();
        verifyI2cAfterWake();
        verifyI2cAfterSettle();
        restoreI2cDevices();
    }
    assert(buses[0].recoveries == 0 && buses[1].recoveries == 0);
    expectDevices(0, 0);
}

void fault()
{
    fail(0);
    tick(10);
    assert(buses[0].recoveries == 3);
    assert(buses[1].recoveries == 0);
    expectDevices(0, 0);
}

void faultBusy()
{
    fail(0, I2cStatus::Busy);
    tick(5);
    assert(buses[0].recoveries == 5);
    buses[0].status = I2cStatus::Busy;
    tick(5);
    assert(buses[0].recoveries == 5);
    fail(0, I2cStatus::PinConflict);
    tick(5);
    assert(buses[0].recoveries == 8);
    expectDevices(0, 0);
}

void unknown()
{
    buses[0].status = I2cStatus::HardwareUnverified;
    buses[0].result = I2cStatus::HardwareUnverified;
    tick(5);
    assert(buses[0].recoveries == 3);
    expectDevices(0, 0);
}

void episodes()
{
    fail(0);
    tick(2);
    buses[0].result = I2cStatus::Ready;
    tick(5);
    assert(buses[0].recoveries == 3);
    expectDevices(1, 1);
    fail(0);
    tick(10);
    assert(buses[0].recoveries == 6);
    expectDevices(1, 1);
    // A new power transition gives an exhausted controller a new budget.
    verifyI2cAfterWake();
    for (int i = 0; i < 5; ++i)
        verifyI2cAfterSettle();
    restoreI2cDevices();
    tick(10);
    assert(buses[0].recoveries == 9);
}

void wake()
{
    gateClosed = true;
    powerSaving = true;
    pwr_status = false;
    verifyI2cAfterWake();
    for (int controller = 0; controller < 2; ++controller) {
        assert(buses[controller].checks == (controller == pmu ? 1 : 0));
        assert(buses[controller].recoveries == (controller == pmu ? 1 : 0));
    }

    pwr_status = true;
    verifyI2cAfterSettle();
    for (int controller = 0; controller < 2; ++controller) {
        assert(buses[controller].checks == 1);
#ifdef TEST_SINGLE
        assert(buses[controller].recoveries == (controller == 0 ? 1 : 0));
#else
        assert(buses[controller].recoveries == 1);
#endif
    }
    gateClosed = false;
    restoreI2cDevices();
    expectDevices(0, 0);
}

void wakeFault()
{
    gateClosed = true;
    powerSaving = true;
    pwr_status = false;
    // The advisory snapshot still says Ready. The explicit wake check
    // observes loss under the owner lock and fails its first recovery.
    buses[0].result = I2cStatus::BeginFailed;
    verifyI2cAfterWake();
    pwr_status = true;
    verifyI2cAfterSettle();
    assert(buses[0].recoveries == 1);
    assert(buses[0].status == I2cStatus::RecoveryRequired);
    gateClosed = false;
    restoreI2cDevices();
    powerSaving = false;
    tick(10);
    assert(buses[0].recoveries == 3);
    expectDevices(0, 0);
}

void parked()
{
    gateClosed = true;
    powerSaving = true;
    pwr_status = false;
    fail(0);
    fail(1);
    tick(5);
    for (int controller = 0; controller < 2; ++controller) {
        assert(buses[controller].checks == (controller == pmu ? 5 : 0));
        assert(buses[controller].recoveries == (controller == pmu ? 3 : 0));
    }

    // Also cover independently cut peripheral power without a parked FSM.
    powerSaving = false;
    tick(5);
    for (int controller = 0; controller < 2; ++controller)
        assert(buses[controller].checks == (controller == pmu ? 10 : 0));

    // The GPIO may already be enabled while other rails are still settling.
    powerSaving = true;
    pwr_status = true;
    tick(5);
    for (int controller = 0; controller < 2; ++controller)
        assert(buses[controller].checks == (controller == pmu ? 15 : 0));
    expectDevices(0, 0);
}

void verifyBusy()
{
    gateClosed = true;
    powerSaving = true;
    pwr_status = false;
    buses[0].status = I2cStatus::Busy;
    buses[1].status = I2cStatus::Busy;
    verifyI2cAfterWake();
    if (pmu >= 0) {
        buses[pmu].status = I2cStatus::Ready;
        tick();
        assert(buses[pmu].recoveries == 1);
    }
    pwr_status = true;
    verifyI2cAfterSettle();
    gateClosed = false;
    powerSaving = false;
    for (auto &bus : buses)
        bus.status = I2cStatus::Ready;
    tick(5);
    assert(buses[0].recoveries == 1);
#ifdef TEST_SINGLE
    assert(buses[1].recoveries == 0);
#else
    assert(buses[1].recoveries == 1);
#endif
    expectDevices(0, 0);
}

void devices()
{
#ifndef TEST_SINGLE
    fail(1, I2cStatus::Ready);
    tick();
    assert(buses[1].recoveries == 1);
    expectDevices(0, 0);
#endif
    fail(0, I2cStatus::Ready);
    tick();
    assert(buses[0].recoveries == 1);
    expectDevices(1, 1);
    tick(5);
    expectDevices(1, 1);
    assert(displayInvalidations == 0);
}

// The control pin feeds the panel. An OLED waits for its bus, a TFT for the display itself.
void pin()
{
    gateClosed = powerSaving = true;
    pwr_status = false;
    noteDisplayPowerOff();
#if defined OLED || defined ST7735_160x80
    assert(displayInvalidations == 1);
#endif
    tick(5);
    expectDevices(0, 0);
    gateClosed = powerSaving = false;
    pwr_status = true;
    restoreI2cDevices();
    tick(5);
#ifdef OLED
    expectDevices(1, 0);
#else
    expectDevices(0, 0);
#endif
}

void rail()
{
    gateClosed = true;
    powerSaving = true;
    pwr_status = false;
#ifdef T_BEAM_S3_SUPREME
    noteDisplayPowerOff(); // As cutPmuRails() does.
#endif
#if defined(T_BEAM_S3_SUPREME) && defined(OLED)
    assert(displayInvalidations == 1);
#else
    assert(displayInvalidations == 0);
#endif
    tick(5);
    expectDevices(0, 0);

    verifyI2cAfterWake();
    pwr_status = true;
    verifyI2cAfterSettle();
    gateClosed = false;
    // A device claim must wait for a genuinely available primary controller.
    buses[0].status = I2cStatus::Busy;
    restoreI2cDevices();
    expectDevices(0, 0);
    buses[0].status = I2cStatus::Ready;
    restoreI2cDevices();
    powerSaving = false;
    tick(5);
#if defined(T_BEAM_S3_SUPREME) && defined(OLED)
    expectDevices(1, 0);
#else
    expectDevices(0, 0);
#endif
}

void retry()
{
    displayRestored = false;
    boostSet = false;
    fail(0, I2cStatus::Ready);
    tick(5);
    expectDevices(3, 3);
    assert(buses[0].recoveries == 1);
    // NACK or device absence cannot trigger a controller restart.
    tick(5);
    assert(buses[0].recoveries == 1);

    fail(0, I2cStatus::Ready);
    displayRestored = true;
    boostSet = true;
    tick(5);
    expectDevices(4, 4);
    assert(buses[0].recoveries == 2);
}
} // namespace

bool pwr_status = true;

bool fw::power::isPowerSaving() { return powerSaving; }

I2cStatus fw::bus::i2cRecoveryStatus(int controller)
{
    auto &bus = buses[controller];
    ++bus.checks;
#ifdef TEST_SINGLE
    if (controller == 1)
        return I2cStatus::Unsupported;
#endif
    return bus.status;
}

I2cStatus fw::bus::recoverI2c(int controller, uint32_t timeoutMs)
{
    assert(timeoutMs == 0);
    auto &bus = buses[controller];
    ++bus.recoveries;
    if (bus.result == I2cStatus::Ready)
        bus.status = I2cStatus::Ready;
    else if (bus.result == I2cStatus::BeginFailed)
        bus.status = I2cStatus::RecoveryRequired;
    return bus.result;
}

#ifdef ST7735_160x80
void invalidateTftPower() { ++displayInvalidations; }
#endif
#ifdef OLED
void invalidateOledPower()
{
    ++displayInvalidations;
}

bool restoreOled()
{
    assert(!gateClosed && pwr_status);
    assert(buses[0].status == I2cStatus::Ready);
    ++displayRestores;
    return displayRestored;
}
#endif

#if defined(APRS_LORA_HT) && defined(IP5306)
bool ip5306SetBoostOutputEnable(bool enable)
{
    assert(enable);
    assert(!gateClosed && pwr_status);
    assert(buses[0].status == I2cStatus::Ready);
    ++boostSets;
    return boostSet;
}
#endif

int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *scenario = argv[1];
    if (std::strcmp(scenario, "healthy") == 0) healthy();
    else if (std::strcmp(scenario, "unapproved") == 0) unapproved();
    else if (std::strcmp(scenario, "fault") == 0) fault();
    else if (std::strcmp(scenario, "fault_busy") == 0) faultBusy();
    else if (std::strcmp(scenario, "unknown") == 0) unknown();
    else if (std::strcmp(scenario, "episodes") == 0) episodes();
    else if (std::strcmp(scenario, "wake") == 0) wake();
    else if (std::strcmp(scenario, "wake_fault") == 0) wakeFault();
    else if (std::strcmp(scenario, "parked") == 0) parked();
    else if (std::strcmp(scenario, "verify_busy") == 0) verifyBusy();
    else if (std::strcmp(scenario, "devices") == 0) devices();
    else if (std::strcmp(scenario, "rail") == 0) rail();
    else if (std::strcmp(scenario, "pin") == 0) pin();
    else if (std::strcmp(scenario, "retry") == 0) retry();
    else assert(false);
}
