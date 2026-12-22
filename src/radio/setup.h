#pragma once

#include "config_persistence.h"
#include <cstdint>

// Keeps the radio chips at the stored settings, whoever wrote them: AT, a web page,
// a loaded file or the factory settings. A writer only needs a settings::Edit.
// taskAPRSPoll sees the new generation, waits until the values stay the same for a
// moment and sets the chip up. A chip that does not answer is tried again after 1, 2, 5
// and 10 s, then every 30 s. Channel 1 or 2.
namespace fw::radio {

// The first setup of each radio, before taskAPRSPoll uses them. What cannot be done
// here is left to the poll.
void startRadios();

// For taskAPRSPoll, before each poll. A frame that is queued or on air goes out
// first, with the settings it was queued for. One that waits for a failed radio is
// dropped if its format changes.
void followSettings();

// True from a change of the settings until the result is in APRS_radioStatus().
// Also for a moment after any other edit, until the poll has looked at it, and as long as
// the new settings do not fit together.
bool setupPending(uint8_t channel);

// The new settings do not fit together. That can stay so for good: nothing may wait for it.
bool setupHeld(uint8_t channel);
// The key of the first stored setting that does not fit the others, or null. Also if the
// radio works with it, because it had it at the start. While held, the one it waits for.
const char *unfitSetting(uint8_t channel);

// Every chip has the stored settings. Call it under the settings lock.
bool chipsFollow();

// Hold one while a frame is encoded and queued for a radio. If it is true, the
// stored settings are those of the chip and neither of them can change. It is false
// while they change, during the setup, and when another task holds the settings.
class SameSettings
{
public:
    explicit SameSettings(uint8_t channel);
    explicit operator bool() const { return same_; }

private:
    settings::Read read_;
    bool same_;
};

} // namespace fw::radio
