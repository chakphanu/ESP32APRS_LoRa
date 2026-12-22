#pragma once

#include "sensor.h"
#include "sensors/snapshot.h"

namespace fw::sensor {

// One bit for each row that some enabled input can give a reading. The types that an
// input measures decide, not whether a device answers.
uint16_t servedRows(const SensorInfo (&rows)[SENSOR_NUMBER]);

// A private view for one render on the screen, without overdue readings. Labels are
// terminated even if settings contain a full-width field without a terminator.
struct MonitorLabel {
    char parm[16];
    char unit[11];
    unsigned int digits; // After the point, for the screen and the web page.
    bool enabled;
    bool served; // One of servedRows().
    uint8_t type;
    uint8_t note; // SensorNote of config/normalize.h
};

struct Monitor {
    MonitorLabel labels[SENSOR_NUMBER];
    SampleSnapshot snapshot;
    bool labelsAvailable;
    bool readingsAvailable;

    bool sampleValid(unsigned row) const;
};

// The same view with averages, times and overdue readings. It is larger, for the Web API.
struct DetailedMonitor {
    MonitorLabel labels[SENSOR_NUMBER];
    SensorSnapshot snapshot;
    bool labelsAvailable;
    bool readingsAvailable;

    bool sampleValid(unsigned row) const;
    bool averageValid(unsigned row) const;
    // A valid sample that the worker should have replaced by now.
    bool sampleOld(unsigned row, uint32_t nowMs) const;
    // Outside of what the quantity can have, or at the end of what the chip can measure.
    bool sampleUnlikely(unsigned row) const;
};

// Capture labels and input version together, then copy the published readings
// outside the settings lock. The caller owns all data in the result.
void captureMonitor(Monitor &out);
void captureMonitor(DetailedMonitor &out);

} // namespace fw::sensor
