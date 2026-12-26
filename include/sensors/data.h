#pragma once

#include <stdint.h>

#define SENSOR_NUMBER   10

typedef struct SensorData_Struct
{
    double sample;      //Value of sample
    double average;     //Value of average
    double sum;
    uint32_t counter; // A long window can hold more than 65535 samples.
    unsigned long int timeSample;
    unsigned long int timeAvg;
    unsigned long int timeTick;
    uint16_t sampleSeconds = 0; // Period when the sample was taken.
    bool visable;
    bool atLimit = false; // The chip can measure no more, see Measured.
    bool missing = false; // Was overdue; holds until the next good reading.
} SensorData;

namespace fw::sensor {

// The worker tries again this long after a read that failed.
constexpr uint32_t readRetryMs = 30000;

// True when a new sample was due and the first retry has not brought one either.
// The row stays valid for the screen and the web page, which mark such a value.
// Everything that the device sends or logs leaves it out: see copyCurrent().
constexpr bool sampleOverdue(uint32_t ageMs, uint16_t sampleSeconds)
{
    return ageMs > uint32_t(sampleSeconds) * 1000 + readRetryMs;
}

} // namespace fw::sensor
