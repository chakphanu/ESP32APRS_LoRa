#pragma once

#include "core/snapshot.h"
#include "sensors/data.h"

namespace fw::sensor {

struct Observation {
    double sample;
    double average;
    uint32_t sampledMs;
    uint32_t averagedMs;
    uint32_t sampleSeq;
    uint32_t sourceEpoch;
    uint16_t sampleSeconds; // Period when the sample was taken.
    bool atLimit;
    bool missing = false;
    uint32_t sampledS = 0; // Uptime of the sample: the age of a missing one outlives millis().

    bool overdue(uint32_t nowMs) const {
        return missing || sampleOverdue(nowMs - sampledMs, sampleSeconds);
    }
};

struct Readings {
    Observation rows[SENSOR_NUMBER];
    uint32_t inputsVersion;
    uint16_t visible;
    uint16_t averaged;

    bool valid(unsigned row) const {
        return row < SENSOR_NUMBER && (visible & (uint16_t{1} << row));
    }
    bool hasAverage(unsigned row) const {
        return row < SENSOR_NUMBER && (averaged & (uint16_t{1} << row));
    }
    // The visible rows without those whose sample is overdue.
    uint16_t current(uint32_t nowMs) const {
        uint16_t rowsNow = visible;
        for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
            if (rows[row].overdue(nowMs))
                rowsNow &= ~(uint16_t{1} << row);
        return rowsNow;
    }
};

static_assert(SENSOR_NUMBER <= 16, "A row must fit in the visibility mask");
using SensorSnapshot = fw::data::Snapshot<Readings>;

// A compact copy for displays and numeric telemetry. It has no independent
// storage or lifetime at the producer.
struct Samples {
    double sample[SENSOR_NUMBER];
    uint32_t inputsVersion;
    uint16_t visible;

    bool valid(unsigned row) const {
        return row < SENSOR_NUMBER && (visible & (uint16_t{1} << row));
    }
};
using SampleSnapshot = fw::data::Snapshot<Samples>;

// Called once before boot tasks start.
bool initializeSnapshots();

// Loop-only, after the parked worker has been deleted.
void withdrawSnapshots();

// Capture the version alongside the consumer's settings under the settings
// guard, or use immutable boot settings. Zero means no matching inputs yet.
uint32_t requestedInputsVersion();

// Call after releasing the settings guard. Never returns a borrowed pointer.
fw::data::ReadStatus copyLatest(SensorSnapshot &out, uint32_t expectedInputsVersion);

// The same for the screen and everything that the device sends or logs: a row whose
// sample is overdue is not visible in the copy.
fw::data::ReadStatus copyCurrent(SensorSnapshot &out, uint32_t expectedInputsVersion);
fw::data::ReadStatus copyCurrent(SampleSnapshot &out, uint32_t expectedInputsVersion);

} // namespace fw::sensor
