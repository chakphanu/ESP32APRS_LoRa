#include "format.h"
#include "pressure.h"
#include "value.h"
#include "writer.h"

#include <cinttypes>

namespace fw::wx {

size_t formatJson(const WeatherData &data, float altitude, int64_t seconds,
                  char *out, size_t capacity)
{
    Writer writer(out, capacity);
    const uint32_t active = data.visable;

    // The legacy printf read the low 32 bits of time_t as a signed integer.
    const uint32_t lowSeconds = static_cast<uint32_t>(seconds);
    const int64_t signedSeconds = lowSeconds <= INT32_MAX
                                  ? lowSeconds
                                  : static_cast<int64_t>(lowSeconds) - INT64_C(4294967296);
    writer.appendFormat("{\"timeStamp\":\"%" PRId32 "\"", static_cast<int32_t>(signedSeconds));

    uint32_t whole;
    if ((active & WX_WIND_DIR) && detail::roundWhole(data.winddirection, whole))
        writer.appendFormat(",\"windCourse\":\"%" PRIu32 "\"", whole);

    if (active & WX_WIND_SPD)
        writer.appendFormat(",\"windSpeed\":\"%.1f\"", data.windspeed);

    if ((active & (WX_WIND_SPD | WX_WIND_GUST)) == (WX_WIND_SPD | WX_WIND_GUST))
        writer.appendFormat(",\"windGust\":\"%.1f\"", data.windgust);

    if (active & WX_TEMP)
        writer.appendFormat(",\"Temperature\":\"%.2f\"", data.temperature);

    if (active & WX_RAIN)
        writer.appendFormat(",\"Rain\":\"%.1f\"", data.rain);

    if (active & WX_RAIN24HR)
        writer.appendFormat(",\"Rain24h\":\"%.1f\"", data.rain24hr);

    if (active & WX_RAIN_GMT)
        writer.appendFormat(",\"RainGMT\":\"%.1f\"", data.rainmidnight);

    if (active & WX_HUMIDITY)
        writer.appendFormat(",\"Humidity\":\"%.1f\"", data.humidity);

    if (active & WX_BARO)
        writer.appendFormat(",\"Barometric\":\"%.2f\"", standardMslPressurePa(data.barometric, altitude) / 100.0F);

    if ((active & WX_LUMINOSITY) && detail::roundWhole(data.solar, whole))
        writer.appendFormat(",\"solarRad\":\"%" PRIu32 "\"", whole);

    if (active & WX_VBAT)
        writer.appendFormat(",\"Voltage\":\"%.2f\"", data.vbat);

    if (active & WX_IBAT)
        writer.appendFormat(",\"Current\":\"%.3f\"", data.ibat * 1000.0); // In mA.

    if (active & WX_VSOLAR)
        writer.appendFormat(",\"VSolar\":\"%.2f\"", data.vsolar);

    writer.append("}");
    return writer.size();
}

} // namespace fw::wx
