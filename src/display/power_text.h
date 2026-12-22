#pragma once

namespace fw::display {

// The transmit power for the panel. Without a PA on the board it is one number, the output
// with the gain that the user has set. With one it is the drive into the PA, and after a
// '>' about what comes out, or '?'.
struct PowerText
{
    const char *label;
    char power[16];
};
PowerText powerText(unsigned radio, int drive, int gain, int maxPower);

} // namespace fw::display
