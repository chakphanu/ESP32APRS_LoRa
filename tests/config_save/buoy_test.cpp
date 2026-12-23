#include "board/adc.h"
#include "board/battery.h"
#include "app/restart.h"
#include "board/battery_state.h"
#include "board/pmu_bus.h"
#include "board/power.h"
#include "board/power_state.h"
#include "config.h"
#include "display/runtime.h"
#include "gnss/quality.h"
#include "position/gnss.h"
#include "radio/rest_claim.h"
#include <esp_sleep.h>
#include <freertos/FreeRTOS.h>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

enum class Operation { Save, Morse, RadioRests, PanelDark, PanelOff, PowerOff, RadioGoesOn, NoWake, WakeTimer, DeepSleep };
static std::vector<Operation> operations;
static std::string morseText;

bool VbatRead;
bool VBat_Flag;
float VBat;
float TempNTC = 25;
static fw::data::ReadStatus qualityStatus = fw::data::ReadStatus::Ok;
fw::data::ReadStatus fw::gnss::captureFixQuality(fw::gnss::FixQuality &out)
{
    if (qualityStatus == fw::data::ReadStatus::Ok)
        out = {5, 0};
    return qualityStatus;
}
static fw::position::PositionSnapshot gpsSnapshot{};
static fw::data::ReadStatus gpsStatus = fw::data::ReadStatus::Empty;
static unsigned positionCopies = 0;
fw::data::ReadStatus fw::gnss::capturePosition(fw::position::PositionSnapshot &out)
{
    assert(!activityLocked);
    ++positionCopies;
    if (gpsStatus == fw::data::ReadStatus::Ok)
        out = gpsSnapshot;
    return gpsStatus;
}
extern uint8_t morseState;
static uint32_t batteryMillivolts;
static bool readOk;
static unsigned adcCalls;
static unsigned directCalls;
static std::optional<float> voltageDuringMorse;

namespace fw::settings
{
void service()
{
    assert(!activityLocked);
    operations.push_back(Operation::Save);
}
}

namespace fw::board
{
bool readBatteryMillivolts(BatteryUse use, uint32_t &out)
{
    assert(use == BatteryUse::Maintenance);
    assert(!VbatRead && !VBat_Flag);
    ++adcCalls;
    if (!readOk)
        return false;
    out = batteryMillivolts;
    return true;
}
}

// Model the legacy direct reader's zero-on-failure result for the red test.
void analogReadResolution(int bits) { assert(bits == 12); ++directCalls; }
void analogSetAttenuation(int attenuation) { assert(attenuation == 11); ++directCalls; }
uint32_t analogReadMilliVolts(int pin)
{
    assert(pin == 0);
    ++directCalls;
    return readOk ? batteryMillivolts : 0;
}

void flash_morse_text(char *text, size_t length)
{
    assert(!activityLocked && text && length > 0);
    morseText.assign(text, length);
    operations.push_back(Operation::Morse);
    if (voltageDuringMorse)
        VBat = *voltageDuringMorse;
}

bool pwr_status;
Configuration config;
void restRadios()
{
    assert(!activityLocked);
    operations.push_back(Operation::RadioRests);
}
// Off for good only before the deep sleep. The device goes on after the other cut.
void darkenDisplay(bool forGood) { operations.push_back(forGood ? Operation::PanelOff : Operation::PanelDark); }
void APRS_resume() { assert(false); } // Not without releaseRadios(), which lets the packets go.
void releaseRadios() { operations.push_back(Operation::RadioGoesOn); }
void keepTelemetryCounts() {} // The deep sleep keeps the counts, see tests/telemetry_tx.
void keepLostInSleep() {} // The DROP count of the queue, see tests/battery_sleep.
bool fw::board::tryPowerOff(const PowerControl &control, const fw::radio::RestClaim &rest)
{
    assert(control.gpio == config.pwr_gpio && control.active == config.pwr_active && rest.mayCut());
    operations.push_back(Operation::PowerOff);
    pwr_status = false;
    return true;
}

int esp_sleep_disable_wakeup_source(int source)
{
    assert(source == ESP_SLEEP_WAKEUP_ALL);
    operations.push_back(Operation::NoWake);
    return 0;
}
void esp_sleep_enable_timer_wakeup(uint64_t duration)
{
    assert(duration == 600000000);
    operations.push_back(Operation::WakeTimer);
}

struct Sleeping {};
void esp_deep_sleep_start()
{
    operations.push_back(Operation::DeepSleep);
    throw Sleeping{};
}

static void expect(std::optional<uint32_t> sample, float previousVoltage, uint8_t state,
                   std::initializer_list<Operation> expected, const char *expectedMorse,
                   std::optional<float> updatedVoltage = {}, bool powered = true)
{
    pwr_status = powered;
    operations.clear();
    morseText.clear();
    VBat = previousVoltage;
    VBat_Flag = true;
    VbatRead = false;
    readOk = sample.has_value();
    batteryMillivolts = sample.value_or(0);
    voltageDuringMorse = updatedVoltage;
    morseState = state;
    adcCalls = 0;
    directCalls = 0;
    try
    {
        serviceBattery();
    }
    catch (const Sleeping &)
    {
    }
    if (operations != std::vector<Operation>(expected) || morseText != expectedMorse)
    {
        std::fprintf(stderr, "BUOY: unexpected operations or Morse '%s' from %.2f to %.2f V (state %u, ADC %s %u mV)\n",
                     morseText.c_str(), previousVoltage, VBat, state, readOk ? "success" : "failure", batteryMillivolts);
        std::abort();
    }
    const float measuredVoltage = sample ? static_cast<double>(*sample) * 0.0028F : previousVoltage;
    assert(VBat == updatedVoltage.value_or(measuredVoltage));
    assert(VBat_Flag == readOk && !VbatRead && adcCalls == 1);
    assert(directCalls == 0);
    assert(morseState == (state == 5 ? 0 : state + 1));
}

static void heartbeat(float voltage, fw::data::ReadStatus status, bool valid, uint32_t seq,
                      const char *expectedMorse)
{
    operations.clear();
    morseText.clear();
    VBat = voltage;
    VBat_Flag = false;
    VbatRead = false;
    voltageDuringMorse.reset();
    gpsStatus = status;
    gpsSnapshot.value.source = fw::position::Source::Gnss;
    gpsSnapshot.value.valid = valid;
    gpsSnapshot.value.locationSeq = seq;
    // The deprecated sticky flag must not drive the heartbeat any more.
    gpsSnapshot.value.locationUpdated = true;
    const unsigned copies = positionCopies;
    adcCalls = 0;
    directCalls = 0;
    const uint8_t state = morseState;

    serviceBuoyHeartbeat();

    using Op = Operation;
    assert((operations == std::vector<Op>{Op::Save, Op::Morse, Op::Save}));
    if (morseText != expectedMorse)
    {
        std::fprintf(stderr, "BUOY heartbeat: got '%s' expected '%s' (seq %u)\n",
                     morseText.c_str(), expectedMorse, static_cast<unsigned>(seq));
        std::abort();
    }
    assert(positionCopies == copies + 1);
    assert(VBat == voltage && !VBat_Flag && !VbatRead);
    assert(adcCalls == 0 && directCalls == 0 && morseState == state);
}

static void testHeartbeat()
{
    using fw::data::ReadStatus;
    gpsSnapshot.value.quality = {5, 100};
    // Empty at boot never fires.
    heartbeat(4.1001F, ReadStatus::Empty, true, 0, "A ");
    heartbeat(4.1F, ReadStatus::Empty, true, 7, "E ");
    // A boot publication without a location commit does not fire.
    heartbeat(4.1001F, ReadStatus::Ok, false, 0, "A ");
    // One new sequence fires exactly once.
    heartbeat(4.1001F, ReadStatus::Ok, true, 1, "U ");
    heartbeat(4.1001F, ReadStatus::Ok, true, 1, "A ");
    heartbeat(4.1F, ReadStatus::Ok, true, 2, "I ");
    heartbeat(4.1F, ReadStatus::Ok, true, 2, "E ");
    // Several commits between heartbeats count as one update.
    heartbeat(4.1F, ReadStatus::Ok, true, 9, "I ");
    // Busy defers: no update now, and the pending update is not lost.
    heartbeat(4.1001F, ReadStatus::Busy, true, 10, "A ");
    heartbeat(4.1F, ReadStatus::Busy, true, 10, "E ");
    heartbeat(4.1001F, ReadStatus::Ok, true, 10, "U ");
    heartbeat(4.1001F, ReadStatus::Ok, true, 10, "A ");
    // Empty after a withdrawal neither fires nor consumes the next update.
    heartbeat(4.1001F, ReadStatus::Empty, true, 11, "A ");
    heartbeat(4.1001F, ReadStatus::Ok, true, 11, "U ");
    // A changed sequence without a valid fix does not fire.
    heartbeat(4.1001F, ReadStatus::Ok, false, 12, "A ");
    heartbeat(4.1001F, ReadStatus::Ok, true, 12, "A ");
    // Fix age: the producer withdraws an old fix by republishing it with
    // valid = false and the same sequence. That reads as no GPS and does not
    // consume anything; the first commit after re-acquisition fires once.
    heartbeat(4.1001F, ReadStatus::Ok, true, 20, "U ");
    heartbeat(4.1001F, ReadStatus::Ok, false, 20, "A ");
    heartbeat(4.1F, ReadStatus::Ok, false, 20, "E ");
    heartbeat(4.1001F, ReadStatus::Ok, true, 21, "U ");
    heartbeat(4.1001F, ReadStatus::Ok, true, 21, "A ");
    // Wrap-around: the sequence is compared with != only.
    heartbeat(4.1F, ReadStatus::Ok, true, UINT32_MAX, "I ");
    heartbeat(4.1F, ReadStatus::Ok, true, 0, "I ");
    heartbeat(4.1F, ReadStatus::Ok, true, 0, "E ");
    heartbeat(4.1F, ReadStatus::Ok, true, 1, "I ");
}

// Each consumer owns its cursor. Reading through one cursor never hides an
// update from another, whatever the order of their reads.
static void testIndependentCursors()
{
    using fw::data::ReadStatus;
    fw::position::PositionData fix{};
    fix.valid = true;
    fw::position::LocationCursor buoy;
    fw::position::LocationCursor other;
    fix.locationSeq = 1;
    assert(buoy.advance(ReadStatus::Ok, fix));
    assert(!buoy.advance(ReadStatus::Ok, fix));
    assert(other.advance(ReadStatus::Ok, fix));
    assert(!other.advance(ReadStatus::Ok, fix));
    fix.locationSeq = 2;
    assert(!other.advance(ReadStatus::Busy, fix));
    assert(buoy.advance(ReadStatus::Ok, fix));
    assert(other.advance(ReadStatus::Ok, fix));
    assert(!buoy.advance(ReadStatus::Empty, fix) && !other.advance(ReadStatus::Ok, fix));
}

int main(int argc, char **argv)
{
    using Op = Operation;
    if (argc > 1 && std::strcmp(argv[1], "failure") == 0)
    {
        // Failed reads must not flash stale battery data or cut power.
        expect({}, 2.9F, 0, {Op::Save}, "");
        return 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "interleave") == 0)
    {
        expect(1035, 5.0F, 0, {Op::Morse, Op::RadioRests, Op::PanelOff, Op::PowerOff, Op::NoWake, Op::WakeTimer, Op::DeepSleep}, "B289", 3.3F);
        return 0;
    }

    // Immediate neighbors of both thresholds in raw millivolts.
    // A different task may publish another voltage while Morse is flashing.
    for (uint8_t state = 0; state < 3; ++state)
    {
        expect(1179, 2.9F, state, {Op::Morse, Op::Save}, state == 0 ? "B330" : state == 1 ? "T2500" : "S5", 2.9F);
        expect(1178, 4.2F, state, {Op::Morse, Op::RadioRests, Op::PanelDark, Op::PowerOff, Op::RadioGoesOn, Op::Save}, state == 0 ? "B329" : state == 1 ? "T2500" : "S5", 2.9F);
        expect(1072, 4.2F, state, {Op::Morse, Op::RadioRests, Op::PanelDark, Op::PowerOff, Op::RadioGoesOn, Op::Save}, state == 0 ? "B300" : state == 1 ? "T2500" : "S5", 4.2F);
        expect(1071, 4.2F, state, {Op::Morse, Op::RadioRests, Op::PanelOff, Op::PowerOff, Op::NoWake, Op::WakeTimer, Op::DeepSleep}, state == 0 ? "B299" : state == 1 ? "T2500" : "S5", 4.2F);
    }
    expect({}, 2.9F, 0, {Op::Save}, "");
    expect({}, 2.9F, 1, {Op::Morse, Op::Save}, "T2500", 0.0F);
    expect({}, 2.9F, 2, {Op::Morse, Op::Save}, "S5", 0.0F);
    // A Busy or Empty GNSS read skips the satellite letter instead of S0.
    for (const auto status : {fw::data::ReadStatus::Busy, fw::data::ReadStatus::Empty})
    {
        qualityStatus = status;
        expect(1179, 2.9F, 2, {Op::Save}, "");
        expect(1071, 4.2F, 2, {Op::RadioRests, Op::PanelOff, Op::PowerOff, Op::NoWake, Op::WakeTimer, Op::DeepSleep}, "");
    }
    qualityStatus = fw::data::ReadStatus::Ok;
    for (uint8_t state = 3; state <= 5; ++state)
    {
        expect({}, 2.9F, state, {Op::Save}, "");
        expect(1179, 2.9F, state, {Op::Save}, "");
        expect(1178, 4.2F, state, {Op::RadioRests, Op::PanelDark, Op::PowerOff, Op::RadioGoesOn, Op::Save}, "");
        expect(1071, 4.2F, state, {Op::RadioRests, Op::PanelOff, Op::PowerOff, Op::NoWake, Op::WakeTimer, Op::DeepSleep}, "");
    }
    // A successful zero reading is valid and triggers the low-voltage path.
    expect(0, 5.0F, 0, {Op::Morse, Op::RadioRests, Op::PanelOff, Op::PowerOff, Op::NoWake, Op::WakeTimer, Op::DeepSleep}, "B0");
    expect(1035, 5.0F, 0, {Op::Morse, Op::RadioRests, Op::PanelOff, Op::PowerOff, Op::NoWake, Op::WakeTimer, Op::DeepSleep}, "B289");
    // Cut before: the radios are not disturbed every 10 s, but the deep sleep still comes.
    expect(1178, 4.2F, 0, {Op::Morse, Op::Save}, "B329", {}, false);
    expect(1071, 4.2F, 0, {Op::Morse, Op::RadioRests, Op::PanelOff, Op::PowerOff, Op::NoWake, Op::WakeTimer, Op::DeepSleep}, "B299", {}, false);
    testHeartbeat();
    testIndependentCursors();
    std::puts("BUOY maintenance: battery samples, Morse cadence, heartbeat, save order and emergency shutdown passed");
}
