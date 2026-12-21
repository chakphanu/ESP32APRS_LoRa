#pragma once

#include "bus/i2c_device.h"

namespace fw::sensor::sht {

enum class Accuracy { High, Medium };
enum class SampleStatus { Succeeded, TransportFailure, InvalidData };

struct Sample {
    float temperature;
    float humidity;
};

struct Command {
    uint8_t bytes[2];
    uint8_t length;
    uint8_t delayMs;
};

bool transfer(bus::I2cTransaction &tx, const Command &command, uint8_t *frame,
              size_t length);
bool validCrc(const uint8_t *word, uint8_t seed);
uint16_t rawWord(const uint8_t *word);

// SHT3x, SHT4x and SHTC1 share the six-byte frame and temperature formula.
bool decodePaired(const uint8_t (&frame)[6], float humidityOffset,
                  float humidityScale, Sample &sample);
SampleStatus readPaired(bus::I2cTransaction &tx, const Command &command,
                        float humidityOffset, float humidityScale, Sample &sample);

bool decodeSht2x(const uint8_t (&temperature)[3], const uint8_t (&humidity)[3],
                 Sample &sample);
SampleStatus readSht2x(bus::I2cTransaction &tx, Sample &sample);
SampleStatus readSht3x(bus::I2cTransaction &tx, Accuracy accuracy, Sample &sample);
SampleStatus readSht4x(bus::I2cTransaction &tx, Accuracy accuracy, Sample &sample);
SampleStatus readShtc1(bus::I2cTransaction &tx, Sample &sample);

} // namespace fw::sensor::sht
