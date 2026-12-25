#include "Arduino.h"
#include "config.h"
#include "board/power.h"
#include "board/power_state.h"
#include "board/pmu.h"

#include "board/i2c_recovery.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

Settings config;
bool pwr_status = true;

enum class Operation { PinMode, Write, FanStop, RailEnable, RailDisable };
struct Entry
{
    Operation operation;
    int pin;
    int value;
};
static std::vector<Entry> trace;
static unsigned logs = 0;
static unsigned panelCuts = 0;
void fw::board::noteDisplayPowerOff() { ++panelCuts; }
void boardLog() { ++logs; }

#include "board/pmu_bus.h"
#include "radio/rest_claim.h"
using fw::radio::RestClaim;
static RadioRest restGranted = RadioRest::None;
RestAnswer APRS_rest(RadioRest level, bool *) { return level <= restGranted ? RestAnswer::Resting : RestAnswer::Busy; }
void APRS_resume() {}

#ifdef NAWS4
#include "mock_bus.h"
#include "bus/i2c.h"
#include "board/bus_pins.h"

static void recordRail(unsigned rail, bool on)
{
    trace.push_back({on ? Operation::RailEnable : Operation::RailDisable,
                     static_cast<int>(rail), 0});
}
#endif

void pinMode(int pin, int mode)
{
#ifdef NAWS4
    test::checkClean();
#endif
    assert(pin >= 0);
    trace.push_back({Operation::PinMode, pin, mode});
}
void digitalWrite(int pin, int level)
{
#ifdef NAWS4
    test::checkClean();
#endif
    assert(pin >= 0);
    trace.push_back({Operation::Write, pin, level});
}
void ledcWrite(int, uint32_t) { assert(!"The light belongs to the display"); }
void fanStop()
{
    trace.push_back({Operation::FanStop, 0, 0});
}

static void checkControl(bool on, const PowerControl &control)
{
    size_t step = 0;
#ifdef T_BEAM_S3_1W
    if (!on)
        assert(trace.at(step++).operation == Operation::FanStop);
#endif
#ifdef NAWS4
    if (fw::board::pmuOnline())
    {
        for (int rail = 0; rail < 5; ++rail)
        {
            const auto &entry = trace.at(step++);
            assert(entry.operation == (on ? Operation::RailEnable : Operation::RailDisable));
            assert(entry.pin == rail);
        }
    }
#endif
    if (control.gpio >= 0)
    {
        const auto &mode = trace.at(step++);
        assert(mode.operation == Operation::PinMode && mode.pin == control.gpio);
        assert(mode.value == (control.active ? OUTPUT : OUTPUT_OPEN_DRAIN));
        const auto &write = trace.at(step++);
        assert(write.operation == Operation::Write && write.pin == control.gpio);
        assert(write.value == (on == control.active ? HIGH : LOW));
    }
    assert(step == trace.size() && pwr_status == on);
}

#ifdef NAWS4
static bool radioHasReset = false;
bool fw::board::radioUsesPin(int pin)
{
    assert(pin == 3);
    return radioHasReset;
}

static unsigned long loseAtDelay = 0;
static bool persistentLoss = false;

static void breakBootBus(unsigned long ms)
{
    if (ms == loseAtDelay)
    {
        // Chip begin may already have succeeded, but preparation has not.
        assert(!fw::board::pmuOnline());
        test::loseBus(0);
        test::buses[0].failBegin = persistentLoss;
        test::delayHook = nullptr;
    }
}

static void breakAfterProbe()
{
    assert(!fw::board::pmuOnline());
    test::loseBus(0);
    test::buses[0].failBegin = persistentLoss;
    test::probeHook = nullptr;
}

static void checkBootFallback()
{
    assert(!fw::board::pmuOnline() && fw::board::powerControlReady());
    assert(test::probes == 0 && PMU.beginCalls == 0 && trace.empty());
    const PowerControl live{config.pwr_gpio, config.pwr_active};
    // The real board still needs GPIO power, regardless of the RTC flag.
    pwr_status = false;
    PowerOn();
    checkControl(true, live);
    trace.clear();
    assert(fw::board::tryPowerOff(live, RestClaim::unasked()));
    checkControl(false, live);
    trace.clear();
    uint8_t nextRail = 0;
    assert(RestoreBoardRails(nextRail) && nextRail == 0 && trace.empty());
    // Later recovery is for other users of the bus. Never initialize PMU late.
    test::buses[0].failBegin = false;
    assert(fw::bus::recoverI2c(0, 500) == fw::bus::I2cStatus::Ready);
    PowerOn();
    checkControl(true, live);
    assert(PMU.beginCalls == 0);
}

static void checkIncompleteBoot()
{
    assert(!fw::board::pmuOnline() && !fw::board::powerControlReady());
    assert(!pwr_status);
    trace.clear();
    const unsigned calls = test::pmuCalls;
    // The bus can recover for other clients but chip setup must not restart.
    test::buses[0].failBegin = false;
    assert(fw::bus::recoverI2c(0, 500) == fw::bus::I2cStatus::Ready);
    PowerOn();
    uint8_t nextRail = 0;
    assert(!pwr_status && trace.empty());
    assert(!RestoreBoardRails(nextRail) && nextRail == 0);
    assert(!fw::board::tryPowerOff({40, true}, RestClaim::unasked()));
    assert(test::pmuCalls == calls && trace.empty());
}

static void testBootFailure(const char *mode)
{
    using namespace test;
    railHook = recordRail;
    if (std::strcmp(mode, "failed_approval") == 0)
    {
        buses[0].failBegin = true;
        assert(!setupPower() && buses[0].starts == 2 && delays.empty());
        checkBootFallback();
    }
    else if (std::strcmp(mode, "early_recovery") == 0)
    {
        buses[0].failBegins = 1;
        assert(setupPower() && buses[0].starts == 2);
        assert(PMU.beginCalls == 1 && probes == 1);
    }
    else if (std::strcmp(mode, "poweron_lost") == 0 || std::strcmp(mode, "poweron_recovery") == 0)
    {
        assert(setupPower());
        trace.clear();
        loseBus(0);
        buses[0].failBegin = std::strcmp(mode, "poweron_lost") == 0;
        PowerOn();
        assert(buses[0].starts == 2 && PMU.beginCalls == 1);
        if (buses[0].failBegin)
        {
            assert(!pwr_status && trace.empty() && fw::board::pmuOnline());
            uint8_t nextRail = 0;
            assert(!RestoreBoardRails(nextRail) && nextRail == 0);
            buses[0].failBegin = false;
            assert(fw::bus::recoverI2c(0, 500) == fw::bus::I2cStatus::Ready);
            assert(RestoreBoardRails(nextRail) && nextRail == 5);
            assert(!pwr_status && PMU.beginCalls == 1);
        }
        else
            checkControl(true, {config.pwr_gpio, config.pwr_active});
    }
    else if (std::strcmp(mode, "failed_rail_config") == 0 || std::strcmp(mode, "failed_register") == 0)
    {
        if (std::strcmp(mode, "failed_register") == 0)
            PMU.failedRegister = 0x36;
        else
            PMU.failedRail = 2;
        assert(!setupPower());
        checkIncompleteBoot();
    }
    else if (std::strncmp(mode, "afterprobe", 10) == 0)
    {
        persistentLoss = std::strstr(mode, "_lost") != nullptr;
        probeHook = breakAfterProbe;
        const bool setup = setupPower();
        assert(setup != persistentLoss && buses[0].starts == 2 && probes == 1);
        assert(PMU.beginCalls == (persistentLoss ? 0U : 1U));
        if (persistentLoss)
        {
            assert(trace.empty());
            checkIncompleteBoot();
        }
        else
            assert(fw::board::pmuOnline());
    }
    else if (std::strcmp(mode, "retry_budget") == 0)
    {
        buses[0].failBegins = 1;
        loseAtDelay = 1000;
        delayHook = breakBootBus;
        assert(!setupPower());
        assert(buses[0].starts == 2 && PMU.beginCalls == 1);
        checkIncompleteBoot();
    }
    else if (std::strcmp(mode, "failed_rail_poweron") == 0)
    {
        assert(setupPower());
        PMU.failedRail = 2;
        trace.clear();
        PowerOn();
        assert(!pwr_status && trace.size() == 3);
        for (unsigned rail = 0; rail < 3; ++rail)
            assert(trace[rail].operation == Operation::RailEnable &&
                   trace[rail].pin == static_cast<int>(rail));
        assert(fw::board::pmuOnline());
    }
    else
    {
        const bool beforeProbe = std::strncmp(mode, "preprobe", 8) == 0;
        loseAtDelay = beforeProbe ? 10 :
                      std::strncmp(mode, "diagnostic", 10) == 0 ? 200 : 1000;
        persistentLoss = std::strstr(mode, "_lost") != nullptr;
        delayHook = breakBootBus;
        const bool setup = setupPower();
        assert(setup != persistentLoss && buses[0].starts == 2);
        if (persistentLoss && beforeProbe)
            checkBootFallback();
        else if (persistentLoss)
            checkIncompleteBoot();
        else
            assert(fw::board::pmuOnline() && PMU.beginCalls == 1 && probes == 1);
    }
    checkClean();
    printf("Board PMU boot case %s passed\n", mode);
}
#endif

// Only sleeping radios may lose their supply.
static void testClaim()
{
    restGranted = RadioRest::Hold;
    RestClaim rest;
    const auto refused = [&] { return !fw::board::tryPowerOff({40, true}, rest) && trace.empty() && pwr_status; };
    pwr_status = true;
    trace.clear();
    assert(refused());
    assert(rest.ask(RadioRest::Hold) && refused());
    restGranted = RadioRest::Asleep;
    assert(rest.ask(RadioRest::Asleep) && fw::board::tryPowerOff({40, true}, rest) && !pwr_status);
    pwr_status = true;
    trace.clear();
}

int main(int argc, char **argv)
{
#ifndef NAWS4
    (void)argc;
    (void)argv;
#else
    assert(fw::bus::initializeI2cOwners());
    assert(!fw::board::powerControlReady());
    if (argc > 1)
    {
        testBootFailure(argv[1]);
        return 0;
    }

    test::railHook = recordRail;
    assert(setupPower());
    assert(fw::board::powerControlReady());
    test::checkClean();
    assert(test::buses[0].starts == 1 && test::buses[0].clock == 100000);
    assert(test::buses[0].sda == 13 && test::buses[0].scl == 14);
    assert(PMU.address == 0x30 && PMU.beginCalls == 1);
    assert(test::probes == 1);
    assert((test::delays == std::vector<unsigned long>{10, 1000, 200}));
#endif
    testClaim();
    for (int pin : {40, 36, 3, -1})
    {
        for (bool active : {true, false})
        {
            const PowerControl control{static_cast<int8_t>(pin), active};
            trace.clear();
            panelCuts = 0;
            assert(fw::board::tryPowerOff(control, RestClaim::unasked()));
            checkControl(false, control);
            #if defined HELTEC_V3_GPS
            assert(panelCuts == (pin == 36));
#elif defined HELTEC_HTIT_TRACKER
            assert(panelCuts == (pin == 3));
#else
            assert(!panelCuts);
#endif

            // Restore using the entered pin and polarity despite live edits.
            config.pwr_gpio = 17;
            config.pwr_active = !active;
            uint8_t nextRail = 0;
            trace.clear();
            assert(RestoreBoardRails(nextRail));
            const unsigned before = logs;
            PowerOnGPIO(control);
            assert(logs == before);
            checkControl(true, control);
        }
    }

    // The boot operates on live settings.
    const PowerControl live{config.pwr_gpio, config.pwr_active};
    trace.clear();
    assert(fw::board::tryPowerOff(live, RestClaim::unasked()));
    checkControl(false, live);
    trace.clear();
    PowerOn();
    checkControl(true, live);
#ifdef NAWS4
    // The checked board rail API stops on the first error and retries only
    // the unfinished rails. It cannot enable GPIO or publish power readiness.
    pwr_status = false;
    PMU.failedRail = 2;
    uint8_t nextRail = 0;
    trace.clear();
    assert(!RestoreBoardRails(nextRail));
    assert(nextRail == 2 && trace.size() == 3 && !pwr_status);
    for (int rail = 0; rail < 3; ++rail)
        assert(trace.at(rail).operation == Operation::RailEnable && trace.at(rail).pin == rail);
    PMU.failedRail = -1;
    trace.clear();
    assert(RestoreBoardRails(nextRail));
    assert(nextRail == 5 && trace.size() == 3 && !pwr_status);
    for (int rail = 2; rail < 5; ++rail)
        assert(trace.at(rail - 2).operation == Operation::RailEnable && trace.at(rail - 2).pin == rail);

    // A busy PMU cannot change rails, GPIO, display or publish success.
    trace.clear();
    pwr_status = true;
    {
        fw::bus::I2cVendorLease held(fw::board::pmuDevice(), 500);
        assert(held);
        test::otherTask = true;
        uint8_t pending = 0;
        assert(!RestoreBoardRails(pending) && pending == 0);
        assert(!fw::board::tryPowerOff(live, RestClaim::unasked()));
        assert(pwr_status && trace.empty());
        pwr_status = false;
        PowerOn();
        assert(!pwr_status && trace.empty());
        test::otherTask = false;
    }
    test::checkClean();

    // The first failed disable leaves the remaining rails alone, retains
    // GPIO/status, and allows a complete restore before another attempt.
    pwr_status = true;
    PMU.failedDisableRail = 2;
    assert(!fw::board::tryPowerOff(live, RestClaim::unasked()));
    assert(trace.size() == 3);
    for (unsigned rail = 0; rail < 3; ++rail)
        assert(trace[rail].operation == Operation::RailDisable &&
               trace[rail].pin == static_cast<int>(rail));
    assert(pwr_status);
    test::checkClean();
    PMU.failedDisableRail = -1;
    trace.clear();
    nextRail = 0;
    assert(RestoreBoardRails(nextRail) && nextRail == 5);
    assert(trace.size() == 5 && pwr_status);
    trace.clear();
    assert(fw::board::tryPowerOff(live, RestClaim::unasked()));
    checkControl(false, live);
    test::checkClean();

    // The original GPIO3 recovery pulse train must run with no bus lease.
    test::probeNack = true;
    test::delays.clear();
    trace.clear();
    assert(setupPower());
    test::checkClean();
    assert((test::delays == std::vector<unsigned long>{10, 7000, 1000, 1000, 1000, 200}));
    assert(trace.size() >= 5);
    assert(trace[0].operation == Operation::PinMode && trace[0].pin == 3);
    for (unsigned i = 1; i <= 4; ++i)
        assert(trace[i].operation == Operation::Write && trace[i].pin == 3 &&
               trace[i].value == (i % 2 ? LOW : HIGH));

    // The same silent PMU, but a radio drives that pin: nothing touches it.
    radioHasReset = true;
    test::delays.clear();
    trace.clear();
    assert(setupPower());
    test::checkClean();
    assert((test::delays == std::vector<unsigned long>{10, 1000, 200}));
    for (const Entry &entry : trace)
        assert(entry.operation == Operation::RailEnable);
    radioHasReset = false;
    test::probeNack = false;

    // Boards without an initialized PMU retain the GPIO-only boot/restore.
    PMU.online = false;
    assert(!setupPower());
    assert(!fw::board::pmuOnline() && fw::board::powerControlReady());
    uint16_t millivolts = 123;
    int percent = 17;
    const unsigned before = test::pmuCalls;
    assert(!fw::board::readPmuBattery(&millivolts, &percent));
    assert(millivolts == 123 && percent == 17 && test::pmuCalls == before);
    trace.clear();
    assert(fw::board::tryPowerOff(live, RestClaim::unasked()));
    checkControl(false, live);
    trace.clear();
    nextRail = 0;
    assert(RestoreBoardRails(nextRail) && nextRail == 0 && trace.empty());
    PowerOn();
    checkControl(true, live);
#endif
    puts("Board power GPIO polarity, omitted GPIO, and legacy entry points passed");
}
