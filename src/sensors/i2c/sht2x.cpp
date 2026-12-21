#include "sht_profile.h"

namespace fw::sensor::sht {

bool decodeSht2x(const uint8_t (&temperature)[3], const uint8_t (&humidity)[3],
                 Sample &sample)
{
    if (!validCrc(temperature, 0x00) || !validCrc(humidity, 0x00) ||
        (temperature[1] & 0x02) || !(humidity[1] & 0x02))
        return false;

    const uint16_t rawTemperature = rawWord(temperature) & 0xFFFC;
    const uint16_t rawHumidity = rawWord(humidity) & 0xFFFC;
    sample.temperature = -46.85f + 175.72f * (rawTemperature / 65536.0f);
    sample.humidity = -6.0f + 125.0f * (rawHumidity / 65536.0f);
    return true;
}

SampleStatus readSht2x(bus::I2cTransaction &tx, Sample &sample)
{
    // No-hold-master temperature and humidity measurements.
    uint8_t temperature[3];
    uint8_t humidity[3];
    if (!transfer(tx, {{0xF3, 0}, 1, 85}, temperature, sizeof(temperature)) ||
        !transfer(tx, {{0xF5, 0}, 1, 85}, humidity, sizeof(humidity)))
        return SampleStatus::TransportFailure;
    return decodeSht2x(temperature, humidity, sample)
        ? SampleStatus::Succeeded : SampleStatus::InvalidData;
}

} // namespace fw::sensor::sht
