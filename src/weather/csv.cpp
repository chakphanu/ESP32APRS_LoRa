#include "csv.h"
#include <cstdlib>
#include <cstring>

namespace fw::wx {

bool parseCsv(const char *stream, WeatherData &data)
{
    const char *prefix = stream ? std::strstr(stream, "MQTT:") : nullptr;
    if (!prefix)
        return false;

    // The next comma terminates numeric conversion. Missing columns in the
    // legacy stream parse as zero, including a missing final gust column.
    const char *cursor = prefix + 5;
    auto next = [&cursor]() {
        const char *field = cursor;
        if (const char *comma = std::strchr(cursor, ','))
            cursor = comma + 1;
        else
            cursor = "";
        return field;
    };
    auto decimal = [&next]() { return static_cast<float>(std::atof(next())); };
    auto integer = [&next]() { return std::strtol(next(), nullptr, 10); };
    next(); // Date
    next(); // Time
    data.rain = decimal();
    data.windspeed = decimal();
    data.winddirection = static_cast<uint16_t>(integer());
    data.solar = static_cast<uint16_t>(integer());
    data.barometric = decimal() * 10.0F;
    data.temperature = decimal();
    data.humidity = decimal();
    data.vbat = decimal();
    data.vsolar = decimal();
    data.ibat = decimal();
    data.pbat = static_cast<uint8_t>(integer());
    data.windgust = decimal();
    data.visable |= WX_RAIN | WX_RAIN24HR | WX_RAIN_GMT | WX_WIND_SPD | WX_WIND_DIR |
                    WX_LUMINOSITY | WX_BARO | WX_WIND_GUST | WX_TEMP | WX_HUMIDITY;
    return true;
}

} // namespace fw::wx
