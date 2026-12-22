// What comes out of a PA behind the chip, and what the panel says about it.
#include "board/radio_drive.h"
#include "display/power_text.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fw::board;

static bool gives(float power, float wanted, int gain = 0, int maxPower = 30)
{
    const RadioOutput out = radioOutput(1, power, gain, maxPower);
    return out.known && std::fabs(out.dBm - wanted) < 0.01F;
}
[[maybe_unused]] static bool unknown(float power, int gain = 0) { return !radioOutput(1, power, gain, 30).known; }
static bool shows(const char *label, const char *power, int chip, int gain = 0, int maxPower = 30)
{
    const fw::display::PowerText text = fw::display::powerText(1, chip, gain, maxPower);
    const bool good = !strcmp(text.label, label) && !strcmp(text.power, power);
    if (!good)
        printf("%s, %s\n", text.label, text.power);
    return good;
}

int main()
{
#if defined(T_BEAM_S3_1W)
    // The points of the maker, whatever gain is stored: 19 and 36 came with older firmware.
    assert(gives(-9, 3, 19, 36) && gives(-6, 8.6F, 19, 36) && gives(-5, 10) && gives(0, 14) && gives(5, 18) && gives(22, 33));
    assert(gives(-7.5F, 5.8F) && gives(-8, 4.8667F) && gives(-2, 12.4F) && gives(3, 16.4F) && gives(10, 22.4118F));
    assert(unknown(-10) && unknown(-9.1F) && unknown(22.1F) && unknown(23, 19)); // No guess outside.
    for (float power = -9; power < 22; power += 0.25F)
        assert(radioOutput(1, power + 0.25F, 0, 30).dBm > radioOutput(1, power, 0, 30).dBm);
    assert(shows("TX PA", "10>~22 dBm", 10, 19, 36) && shows("TX PA", "-9>~3 dBm", -9));
#elif defined(T_BEAM_S3_BPF)
    assert(unknown(10) && shows("TX PA", "10>? dBm", 10));
    assert(gives(10, 28, 18) && shows("TX PA", "10>~28 dBm", 10, 18)); // Measured by the user.
#elif defined(APRS_LORA_HT)
    assert(gives(10, 25, 15) && shows("TX PA", "10>~25 dBm", 10, 15) && shows("TX PA", "22>~30 dBm", 22, 15));
    assert(shows("TX Power", "+10 dBm", 10)); // Without a gain nothing speaks for a PA.
#else
    assert(unknown(10) && gives(10, 30, 20) && gives(17, 27, 10) && gives(17, 30, 20) && gives(-9, 1, 10));
    assert(shows("TX Power", "+10 dBm", 10) && shows("TX Power", "-9 dBm", -9) && shows("TX Power", "+0 dBm", 0));
    assert(shows("TX Power", "+30 dBm", 17, 20)); // As before.
#endif
    // The line of 128 pixels has room for 12 characters after the label.
    for (int power = -18; power <= 22; ++power)
        assert(strlen(fw::display::powerText(1, power, 0, 60).power) <= 12);
    puts("Output after the PA passed");
}
