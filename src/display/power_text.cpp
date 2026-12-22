#include "power_text.h"

#include "board/radio_drive.h"
#include <cmath>
#include <cstdio>

namespace fw::display {

PowerText powerText(unsigned radio, int drive, int gain, int maxPower)
{
    const board::RadioOutput output = board::radioOutput(radio, drive, gain, maxPower);
    const int dBm = output.known ? static_cast<int>(std::lround(output.dBm)) : drive;
    PowerText text{"TX Power", ""};
    const board::Pa pa = board::radioDrive(radio).pa;
    // The gain that the user has set speaks for a PA where nobody else has told.
    if (pa != board::Pa::Fitted && (pa != board::Pa::Unknown || !output.known))
    {
        std::snprintf(text.power, sizeof(text.power), dBm < 0 ? "%d dBm" : "+%d dBm", dBm);
        return text;
    }
    text.label = "TX PA";
    if (output.known)
        std::snprintf(text.power, sizeof(text.power), "%d>~%d dBm", drive, dBm);
    else
        std::snprintf(text.power, sizeof(text.power), "%d>? dBm", drive);
    return text;
}

} // namespace fw::display
