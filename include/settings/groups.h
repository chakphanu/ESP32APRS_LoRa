#pragma once

#include "settings/schema.h"

// The tables of the settings. One file in src/settings owns each group.
namespace fw::settings {

// One radio; the draft is a RadioConfig. Both radios use this table.
extern const Group radioGroup;
// The delay between two transmissions of either radio; the draft is
// Configuration::tx_timeslot.
extern const Group transmitGroup;
// The APRS-IS server. The draft starts at Configuration::aprs_port.
extern const Group serverGroup;

} // namespace fw::settings
