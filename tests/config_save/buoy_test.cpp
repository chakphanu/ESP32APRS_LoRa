#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <vector>

enum class Operation { Save, Morse, PowerOff, WakeTimer, DeepSleep };
static std::vector<Operation> operations;

namespace fw::settings {
void service() { operations.push_back(Operation::Save); }
} // namespace fw::settings

static bool VbatRead;
static bool VBat_Flag;
static float VBat;
static float TempNTC = 25;
static char morse[50];
static uint8_t morseState;
static unsigned batteryMillivolts;
static std::optional<float> voltageDuringMorse;
constexpr int ADC_11db = 11;
constexpr uint32_t uS_TO_S_FACTOR = 1000000;

static struct
{
    struct
    {
        int value() const { return 5; }
    } satellites;
} gps;

static void analogReadResolution(int bits) { assert(bits == 12); }
static void analogSetAttenuation(int attenuation) { assert(attenuation == ADC_11db); }
static unsigned analogReadMilliVolts(int pin)
{
    assert(pin == 0);
    return batteryMillivolts;
}

static void flash_morse_text(const char *text, size_t length)
{
    assert(text && length > 0);
    operations.push_back(Operation::Morse);
    if (voltageDuringMorse)
        VBat = *voltageDuringMorse;
}

static void PowerOff() { operations.push_back(Operation::PowerOff); }

static void esp_sleep_enable_timer_wakeup(uint64_t duration)
{
    assert(duration == 600 * uS_TO_S_FACTOR);
    operations.push_back(Operation::WakeTimer);
}

struct Sleeping {};
[[noreturn]] static void esp_deep_sleep_start()
{
    operations.push_back(Operation::DeepSleep);
    throw Sleeping{};
}

static void maintenance()
{
#include "buoy.inc"
}

static void expect(float voltage, uint8_t state, std::initializer_list<Operation> expected,
                   unsigned rawMillivolts = 0, std::optional<float> updatedVoltage = {})
{
    operations.clear();
    VBat = voltage;
    VBat_Flag = false;
    VbatRead = rawMillivolts != 0;
    batteryMillivolts = rawMillivolts;
    voltageDuringMorse = updatedVoltage;
    morseState = state;
    try
    {
        maintenance();
    }
    catch (const Sleeping &)
    {
    }
    if (operations != std::vector<Operation>(expected))
    {
        std::fprintf(stderr, "BUOY: unexpected operations from %.2f to %.2f V (state %u, ADC %u mV)\n",
                     voltage, VBat, state, rawMillivolts);
        std::abort();
    }
    assert(VBat_Flag == (rawMillivolts != 0));
}

int main()
{
    using Op = Operation;
    for (uint8_t state = 0; state < 3; ++state)
    {
        // The sensor can publish a different voltage while Morse is flashing.
        expect(3.2F, state, {Op::Morse, Op::Save}, 0, 3.3F);
        expect(2.9F, state, {Op::Morse, Op::PowerOff, Op::Save}, 0, 3.2F);
        expect(3.3F, state, {Op::Morse, Op::PowerOff, Op::WakeTimer, Op::DeepSleep}, 0, 2.9F);
        expect(3.3F, state, {Op::Morse, Op::PowerOff, Op::Save}, 0, 3.2F);
        expect(2.9F, state, {Op::Morse, Op::PowerOff, Op::WakeTimer, Op::DeepSleep});
        expect(3.0F, state, {Op::Morse, Op::PowerOff, Op::Save});
        expect(3.2F, state, {Op::Morse, Op::PowerOff, Op::Save});
        expect(3.3F, state, {Op::Morse, Op::Save});
    }
    expect(2.9F, 3, {Op::PowerOff, Op::WakeTimer, Op::DeepSleep});
    expect(3.2F, 3, {Op::PowerOff, Op::Save});
    expect(3.3F, 3, {Op::Save});
    // A new low ADC sample takes precedence over the previous healthy value.
    expect(5.0F, 0, {Op::Morse, Op::PowerOff, Op::WakeTimer, Op::DeepSleep}, 1035);
    std::puts("BUOY maintenance: battery thresholds, save order and emergency shutdown passed");
}
