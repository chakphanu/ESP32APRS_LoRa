#include "core.h"
#include "value.h"

namespace fw::wx {
namespace {

bool project(WeatherData &data, uint32_t flag, double value)
{
    switch (flag)
    {
    case WX_WIND_DIR:       return detail::assign(data.winddirection, value);
    case WX_WIND_SPD:       return detail::assign(data.windspeed, value);
    case WX_WIND_GUST:      return detail::assign(data.windgust, value);
    case WX_TEMP:           return detail::assign(data.temperature, value);
    case WX_RAIN:           return detail::assign(data.rain, value);
    case WX_HUMIDITY:       return detail::assign(data.humidity, value);
    case WX_BARO:           return detail::assign(data.barometric, value);
    case WX_LUMINOSITY:     return detail::assign(data.solar, value);
    case WX_SNOW:           return detail::assign(data.snow, value);
    case WX_SOIL_TEMP:      return detail::assign(data.soil_temp, value);
    case WX_SOIL_MOISTURE:  return detail::assign(data.soil_moisture, value);
    case WX_WATER_TEMP:     return detail::assign(data.water_temp, value);
    case WX_WATER_TDS:      return detail::assign(data.water_tds, value);
    case WX_WATER_LEVEL:    return detail::assign(data.water_level, value);
    case WX_PM25:           return detail::assign(data.pm25, value);
    case WX_PM100:          return detail::assign(data.pm100, value);
    case WX_CO2:            return detail::assign(data.co2, value);
    case WX_CH2O:           return detail::assign(data.ch2o, value);
    case WX_TVOC:           return detail::assign(data.tvoc, value);
    case WX_UV:             return detail::assign(data.uv, value);
    case WX_SOUND:          return detail::assign(data.sound, value);
    case WX_VBAT:           return detail::assign(data.vbat, value);
    case WX_IBAT:           return detail::assign(data.ibat, value);
    case WX_VSOLAR:         return detail::assign(data.vsolar, value);
    default:              return false;
    }
}

void recordGust(WeatherData &data, History &history, bool visible)
{
    if (history.nextGust >= sizeof(history.gust) / sizeof(history.gust[0]))
        history.nextGust = 0;
    history.gust[history.nextGust++] = visible ? data.windgust : 0.0F;
    data.windgust = 0.0F;
    for (float speed : history.gust)
    {
        if (speed > data.windgust)
            data.windgust = speed;
    }
}

} // namespace

void collect(WeatherData &data, History &history, const Source &source, Report report,
             const RainInput &rain)
{
    const bool aprs = report == Report::Aprs;
    data.visable = 0;
    size_t index = 0;
    for (uint32_t flag = WX_WIND_DIR; flag <= WX_VSOLAR; flag <<= 1, ++index)
    {
        // The derived rain fields have never been projected from sensor rows.
        if (flag == WX_RAIN24HR || flag == WX_RAIN_GMT || (!aprs && flag == WX_RAIN))
            continue;

        Binding field{};
        if (source.fields && index < source.fieldCount)
            field = source.fields[index];
        if (!aprs)
            field.average = report == Report::JsonAverage;

        double value = 0.0;
        bool visible = readValue(source.rows, source.rowCount, field, value);
        if (visible)
            visible = project(data, flag, value);

        if (aprs && flag == WX_WIND_GUST)
            recordGust(data, history, visible);
        if (aprs && flag == WX_RAIN)
            accumulate(data, history, data.rain, rain);

        if (visible)
            data.visable |= flag;
    }

    // APRS historically clamps the stored humidity even when the field is missing.
    if (aprs && data.humidity > 99.0F)
        data.humidity = 99.0F;
}

} // namespace fw::wx
