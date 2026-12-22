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
// The weather station: who reports, how often, from where and by which way. The
// draft starts at Configuration::wx_en.
extern const Group weatherGroup;
// The sensor of each weather field, in the order of the WX flags. The keys also
// name the fields in the API. The live side is the whole Configuration.
extern const Group weatherSourcesGroup;
// One row of the sensors; the draft is a SensorInfo.
extern const Group sensorGroup;

} // namespace fw::settings
