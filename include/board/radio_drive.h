#pragma once
#include "board/profile.h"

// The power to set in the radio chip of each board, and what comes out of a power
// amplifier (PA) behind it. All values are dBm. The stored power is always the one of
// the chip: nothing here changes what a chip is told, except that no board gets more
// than its highest drive. Each profile has the drive of its radios.
namespace fw::board
{

// radio is 1 or 2.
constexpr const RadioDrive &radioDrive(unsigned radio) { return profile.radio[radio - 1].drive; }
constexpr int8_t safeDrive(unsigned radio, int8_t power)
{
    return power > radioDrive(radio).highest ? radioDrive(radio).highest : power;
}

struct RadioOutput
{
    bool known;
    float dBm; // Never more than an estimate.
};

// After the PA, for a drive in dBm. Only for display. gain and maxPower are the settings of
// the user, for a module or an amplifier that no row knows; a gain of 0 says nothing.
constexpr RadioOutput radioOutput(unsigned radio, float drive, int gain, int maxPower)
{
    const RadioDrive &row = radioDrive(radio);
    for (unsigned i = 1; i < row.points; ++i)
    {
        const DrivePoint &low = row.curve[i - 1], &high = row.curve[i];
        if (drive >= low.chip && drive <= high.chip)
            return {true, low.output + (drive - low.chip) * (high.output - low.output) / (high.chip - low.chip)};
    }
    if (row.points || gain <= 0)
        return {false, 0};
    return {true, drive + gain > maxPower ? maxPower : drive + gain};
}

} // namespace fw::board
