#pragma once

#include "sensors/snapshot.h"

namespace fw::sensor {

// A private view for one render. Labels are terminated even if settings contain
// a full-width field without a terminator.
struct MonitorLabel {
    char parm[16];
    char unit[11];
    bool enabled;
};

struct Monitor {
    MonitorLabel labels[SENSOR_NUMBER];
    SampleSnapshot snapshot;
    bool labelsAvailable;
    bool readingsAvailable;

    bool sampleValid(unsigned row) const;
};

// Capture labels and input version together, then copy the published readings
// outside the settings lock. The caller owns all data in the result.
void captureMonitor(Monitor &out);

} // namespace fw::sensor
