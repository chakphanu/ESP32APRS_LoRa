#include "board/adc.h"
#include "board/battery.h"
#include "board/battery_state.h"

#include <cassert>
#include <cstdio>
#include <cstring>

bool VBat_Flag;
float VBat, TempNTC;
static uint32_t rawMillivolts;
static bool readOk;
static bool publishDuringRead;
static unsigned adcCalls;
static unsigned directCalls;

#if defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS)
constexpr float divisor = 201.15357F;
#elif defined(APRS_LORA_HT)
constexpr float divisor = 595.24F;
#elif defined(T_BEAM_S3_1W)
constexpr float divisor = 333.289F;
#endif

namespace fw::board
{
bool readBatteryMillivolts(BatteryUse use, uint32_t &out)
{
    assert(use == BatteryUse::Maintenance);
    assert(!VBat_Flag);
    assert(!batterySnapshot().maintenanceValid);
    if (publishDuringRead)
        VBat = 3.5F;
    ++adcCalls;
    if (!readOk)
        return false;
    out = rawMillivolts;
    return true;
}
}

// Direct hardware calls from the legacy implementation allow the same
// tests to run against the baseline and reveal its failure behavior.
void analogReadResolution(int bits) { assert(bits == 12); ++directCalls; }
void analogSetAttenuation(int attenuation) { assert(attenuation == 11); ++directCalls; }
void digitalWrite(int, int) { ++directCalls; }
uint32_t analogReadMilliVolts(int)
{
    ++directCalls;
    return readOk ? rawMillivolts : 0;
}

void keepTelemetryCounts() {}

#if defined(TTGO_T_Beam_V1_2)
static uint16_t pmuMillivolts;
static int pmuPercent;
namespace fw::board
{
bool readPmuBattery(uint16_t *millivolts, int *percent)
{
    assert(millivolts && percent);
    if (!readOk)
        return false;
    *millivolts = pmuMillivolts;
    *percent = pmuPercent;
    return true;
}
}
#endif

int main(int argc, char **argv)
{
#if defined(NAWS4)
    (void)argc;
    (void)argv;
    VBat = 4.25F;
    VBat_Flag = true;
    serviceBattery();
    assert(VBat == 4.25F && !VBat_Flag && adcCalls == 0);
#elif defined(TTGO_T_Beam_V1_2)
    const bool failure = argc > 1 && std::strcmp(argv[1], "failure") == 0;
    readOk = !failure;
    pmuMillivolts = 4100;
    pmuPercent = 76;
    serviceBattery();
    const auto seen = fw::board::batterySnapshot();
    if (failure)
        assert(!seen.maintenanceValid);
    else
    {
        assert(seen.maintenanceValid && seen.voltage == 4.1F && seen.percent == 76);
        pmuPercent = -1; // No battery in the holder.
        serviceBattery();
        assert(fw::board::batterySnapshot().percent == -1);
    }
#else
    if (argc > 1 && std::strcmp(argv[1], "failure") == 0)
    {
        VBat = 4.25F;
        VBat_Flag = true;
        readOk = false;
        serviceBattery();
        assert(VBat == 4.25F && !VBat_Flag);
        assert(adcCalls == 1);
        // A failed conversion must not restore a stale copy over a writer.
        publishDuringRead = true;
        serviceBattery();
        assert(VBat == 3.5F && !VBat_Flag && adcCalls == 2);
    }
    else
    {
        // Cover conversion precision and both zero and nonzero inputs.
        readOk = true;
        for (uint32_t millivolts = 0; millivolts <= 4095; ++millivolts)
        {
            rawMillivolts = millivolts;
            VBat_Flag = false;
            VBat = -1;
            serviceBattery();
            const float expected = static_cast<double>(millivolts) / divisor;
            assert(VBat == expected && VBat_Flag);
            assert(adcCalls == millivolts + 1);
            assert(fw::board::batterySnapshot().percent == -1); // A divider has no gauge.
        }
    }
#endif
    assert(directCalls == 0);
    std::puts("Battery maintenance ADC profile passed");
}
