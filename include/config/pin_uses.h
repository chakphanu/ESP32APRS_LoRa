#pragma once

#include "board/profile.h"
#include "config/groups.h"

// Who has a pin: the settings that are in use, and the parts of the board. Only told to the
// user. The start of a bus or a sensor decides for itself; see board/bus_pins.h.
namespace fw::settings {

struct PinUser
{
    const char *group = nullptr; // nullptr: nobody else. "board": a part without a setting
    uint8_t row = 0;             // from 0
};

// Who else has the pin in field index of the draft. Nobody if the group is not in use.
PinUser otherPinUser(const Config_Struct &config, const LiveGroup &in, unsigned row, unsigned index, const void *draft);

// The pins on the headers that nothing has and that the chip does not need at its start.
// None if nobody has told what is on the headers of this board.
board::PinMask freePins(const Config_Struct &config);

} // namespace fw::settings
