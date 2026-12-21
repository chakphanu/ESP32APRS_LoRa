#include "sht_profile.h"
#include <Arduino.h>

namespace fw::sensor::sht {

bool transfer(bus::I2cTransaction &tx, const Command &command, uint8_t *frame,
              size_t length)
{
    if (!tx.send(command.bytes, command.length))
        return false;
    delay(command.delayMs);
    return tx.receive(frame, length);
}

bool validCrc(const uint8_t *word, uint8_t seed)
{
    uint8_t crc = seed;
    for (int i = 0; i < 2; ++i) {
        crc ^= word[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
    }
    return crc == word[2];
}

uint16_t rawWord(const uint8_t *word)
{
    return (uint16_t{word[0]} << 8) | word[1];
}

bool decodePaired(const uint8_t (&frame)[6], float humidityOffset,
                  float humidityScale, Sample &sample)
{
    if (!validCrc(frame, 0xFF) || !validCrc(frame + 3, 0xFF))
        return false;

    sample.temperature = -45.0f + 175.0f * (rawWord(frame) / 65535.0f);
    sample.humidity = humidityOffset + humidityScale * (rawWord(frame + 3) / 65535.0f);
    return true;
}

SampleStatus readPaired(bus::I2cTransaction &tx, const Command &command,
                        float humidityOffset, float humidityScale, Sample &sample)
{
    uint8_t frame[6];
    if (!transfer(tx, command, frame, sizeof(frame)))
        return SampleStatus::TransportFailure;
    return decodePaired(frame, humidityOffset, humidityScale, sample)
        ? SampleStatus::Succeeded : SampleStatus::InvalidData;
}

} // namespace fw::sensor::sht
