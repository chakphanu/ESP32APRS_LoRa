#include "board/adc.h"
#include "board/battery.h"
#include "board/battery_state.h"
#include "gnss/quality.h"
#include <TinyGPS++.h>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

enum class Operation { Save, Morse, PowerOff, WakeTimer, DeepSleep };
static std::vector<Operation> operations;
static std::string morseText;

bool VbatRead;
bool VBat_Flag;
float VBat;
float TempNTC = 25;
TinyGPSPlus gps;
fw::gnss::FixQuality fw::gnss::fixQuality() { return {5, 0}; }
extern uint8_t morseState;
static uint32_t batteryMillivolts;
static bool readOk;
static unsigned adcCalls;
static unsigned directCalls;
static std::optional<float> voltageDuringMorse;

namespace fw::settings
{
void service() { operations.push_back(Operation::Save); }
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
    assert(text && length > 0);
    morseText.assign(text, length);
    operations.push_back(Operation::Morse);
    if (voltageDuringMorse)
        fw::board::publishSensorVoltage(*voltageDuringMorse);
}

void PowerOff() { operations.push_back(Operation::PowerOff); }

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
                   std::optional<float> updatedVoltage = {})
{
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
        expect(1035, 5.0F, 0, {Op::Morse, Op::PowerOff, Op::WakeTimer, Op::DeepSleep}, "B289", 3.3F);
        return 0;
    }

    // Immediate neighbors of both thresholds in raw millivolts.
    // A different task may publish another voltage while Morse is flashing.
    for (uint8_t state = 0; state < 3; ++state)
    {
        expect(1179, 2.9F, state, {Op::Morse, Op::Save}, state == 0 ? "B330" : state == 1 ? "T2500" : "S5", 2.9F);
        expect(1178, 4.2F, state, {Op::Morse, Op::PowerOff, Op::Save}, state == 0 ? "B329" : state == 1 ? "T2500" : "S5", 2.9F);
        expect(1072, 4.2F, state, {Op::Morse, Op::PowerOff, Op::Save}, state == 0 ? "B300" : state == 1 ? "T2500" : "S5", 4.2F);
        expect(1071, 4.2F, state, {Op::Morse, Op::PowerOff, Op::WakeTimer, Op::DeepSleep}, state == 0 ? "B299" : state == 1 ? "T2500" : "S5", 4.2F);
    }
    expect({}, 2.9F, 0, {Op::Save}, "");
    expect({}, 2.9F, 1, {Op::Morse, Op::Save}, "T2500", 0.0F);
    expect({}, 2.9F, 2, {Op::Morse, Op::Save}, "S5", 0.0F);
    for (uint8_t state = 3; state <= 5; ++state)
    {
        expect({}, 2.9F, state, {Op::Save}, "");
        expect(1179, 2.9F, state, {Op::Save}, "");
        expect(1178, 4.2F, state, {Op::PowerOff, Op::Save}, "");
        expect(1071, 4.2F, state, {Op::PowerOff, Op::WakeTimer, Op::DeepSleep}, "");
    }
    // A successful zero reading is valid and triggers the low-voltage path.
    expect(0, 5.0F, 0, {Op::Morse, Op::PowerOff, Op::WakeTimer, Op::DeepSleep}, "B0");
    expect(1035, 5.0F, 0, {Op::Morse, Op::PowerOff, Op::WakeTimer, Op::DeepSleep}, "B289");
    std::puts("BUOY maintenance: battery samples, Morse cadence, save order and emergency shutdown passed");
}
