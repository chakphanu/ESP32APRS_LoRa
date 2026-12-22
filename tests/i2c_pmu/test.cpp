#include "Arduino.h"
#include "config.h"
#include "board/battery.h"
#include "board/pmu.h"
#include "board/i2c_recovery.h"
#include "board/pmu_bus.h"
#include "board/power.h"
#include "board/power_state.h"
#include "mock_bus.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(T_BEAM_S3_SUPREME)
constexpr unsigned controller = 1;
constexpr int sda = 42, scl = 41;
#elif defined(T_BEAM_S3_BPF)
constexpr unsigned controller = 0;
constexpr int sda = 8, scl = 9;
#elif defined(TTGO_T_Beam_V1_2)
constexpr unsigned controller = 1;
constexpr int sda = 21, scl = 22;
#endif

XPowersAXP2101 PMU;
Settings config;
bool pwr_status = true;
bool VbatRead = false, VBat_Flag = false;
float VBat = 1.25F, TempNTC = 0;
void boardLog() {}
void fw::board::noteDisplayRailOff() { assert(false); }
void pinMode(int, int) {}
void digitalWrite(int, int) {}
void ledcWrite(int, uint32_t) {}

static void checkBattery()
{
    uint16_t mv = 123;
    int percent = 17;
    assert(fw::board::readPmuBattery(&mv, &percent));
    assert(mv == 3950 && percent == 72);
    assert(test::voltageReads == 1 && test::percentReads == 1);
    assert(fw::board::readPmuBattery(nullptr, &percent));
    assert(test::voltageReads == 1 && test::percentReads == 2);
    serviceBattery();
    assert(!VbatRead && VBat_Flag && std::abs(VBat - 3.95F) < 0.0001F);
    const float previous = VBat;
    test::checkClean();

    // Keep both requested outputs and the last published voltage on Busy.
    {
        fw::bus::I2cVendorLease held(fw::board::pmuDevice(), 500);
        assert(held);
        test::otherTask = true;
        mv = 123;
        percent = 17;
        const unsigned before = test::pmuCalls;
        assert(!fw::board::readPmuBattery(&mv, &percent));
        assert(mv == 123 && percent == 17);
        serviceBattery();
        assert(!VbatRead && !VBat_Flag && VBat == previous);
        assert(test::pmuCalls == before);
        test::otherTask = false;
    }
    test::checkClean();
    serviceBattery();
    assert(VBat_Flag && std::abs(VBat - 3.95F) < 0.0001F);

    // Only the task controlling board power may read PMU during a pause.
    {
        fw::bus::I2cPause pause;
        assert(pause);
        pause.commit();
        test::otherTask = true;
        mv = 123;
        percent = 17;
        const unsigned before = test::pmuCalls;
        assert(!fw::board::readPmuBattery(&mv, &percent));
        assert(mv == 123 && percent == 17 && test::pmuCalls == before);
        test::otherTask = false;
        assert(fw::board::readPmuBattery(&mv, &percent));
        assert(mv == 3950 && percent == 72);
        assert(fw::bus::resumeI2c());
    }
    test::checkClean();

    // Lost hardware must invalidate the vendor lease, without a driver call.
    test::loseBus(controller);
    const unsigned before = test::pmuCalls;
    serviceBattery();
    assert(!VBat_Flag && VBat == previous && test::pmuCalls == before);
    test::checkClean();
}

// What setupPower() leaves on, from the schematics.
static void checkRails()
{
    constexpr unsigned always = 1u << DC3 | 1u << DC5 | 1u << ALDO2 | 1u << ALDO3;
#if defined(TTGO_T_Beam_V1_2)
    constexpr unsigned used = always;
#elif defined(T_BEAM_S3_BPF)
    constexpr unsigned used = always | 1u << ALDO1 | 1u << ALDO4 | 1u << BLDO2;
    PMU.rails &= ~(1u << BLDO1); // Feeds nothing and is left alone.
#else
    constexpr unsigned used = always | 1u << ALDO1 | 1u << ALDO4 | 1u << BLDO1 | 1u << BLDO2;
#endif
    assert(PMU.rails == used);
    for (unsigned rail = 0; rail < 13; ++rail)
        assert(!(used & 1u << rail) || PMU.millivolts[rail] == 3300);
}

void checkSensorOffline();
void checkSensor(unsigned controller);

static bool failedApproval;
static void checkStoppedBoot(unsigned long ms)
{
    assert(ms == 500 && !fw::board::pmuOnline());
    assert(PMU.beginCalls == (failedApproval ? 0U : 1U));
    assert(test::pmuCalls == (failedApproval ? 0U : 1U));
    test::checkClean();
    puts("PMU boot failure retains stopped boot and releases lease");
    std::exit(0);
}

int main(int argc, char **argv)
{
    assert(fw::bus::initializeI2cOwners());
    assert(!fw::board::pmuOnline());
    assert(!fw::board::readPmuBattery(nullptr, nullptr));

    const bool sensor = argc > 1 && std::strcmp(argv[1], "sensor") == 0;
    if (sensor)
        checkSensorOffline();
    else if (argc > 1)
    {
        failedApproval = std::strcmp(argv[1], "failed_approval") == 0;
        test::buses[controller].failBegin = failedApproval;
        PMU.online = false;
        test::delayHook = checkStoppedBoot;
        setupPower();
        assert(false);
    }

    setupPower();
    assert(fw::board::pmuOnline());
    assert(PMU.beginCalls == 1 && PMU.address == 0x34);
    assert(PMU.wire->controller() == controller);
    assert(test::buses[controller].starts == 1 && test::buses[controller].clock == 100000);
    assert(test::buses[controller].sda == sda && test::buses[controller].scl == scl);
    assert(test::buses[controller].repeatedBegins == 1);
    assert(test::buses[1 - controller].starts == 0 && test::delays.empty());
    checkRails();
    test::checkClean();
    if (sensor)
        checkSensor(controller);
    else
        checkBattery();
    puts("PMU profile and battery lease passed");
}
