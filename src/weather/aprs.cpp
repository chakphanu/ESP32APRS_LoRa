#include "format.h"
#include "pressure.h"
#include "value.h"
#include "writer.h"

#include <algorithm>
#include <cmath>
#include <cinttypes>

namespace fw::wx {
namespace {

constexpr double mphPerKmh = 1 / 1.609344;

// Keep the legacy integer field widths while avoiding undefined conversions.
uint32_t unsignedField(float value)
{
    if (value < 0.0F)
        return 0;
    if (!(value < 4294967296.0F))
        return UINT32_MAX;
    return static_cast<uint32_t>(value);
}

uint32_t unsignedField(double value)
{
    if (value < 0.0)
        return 0;
    if (!(value < 4294967296.0))
        return UINT32_MAX;
    return static_cast<uint32_t>(value);
}

int32_t signedField(double value)
{
    if (value < -2147483648.0)
        return INT32_MIN;
    if (!(value < 2147483648.0))
        return INT32_MAX;
    return static_cast<int32_t>(value);
}

// Three characters: -99 to -01, then 000 and up.
int32_t fahrenheitField(float celsius)
{
    const int32_t field = signedField(std::round((celsius * 9 / 5) + 32));
    return field < -99 ? -99 : field;
}

// One tag and a fixed number of digits. A value that needs more is left out like
// a missing one, or it would push all following fields out of place.
void appendField(Writer &writer, const char *tag, int digits, bool visible, uint32_t value)
{
    const uint32_t limit = digits == 5 ? 100000 : 1000;
    if (visible && value < limit)
        writer.appendFormat("%s%0*" PRIu32, tag, digits, value);
    else
        writer.appendFormat("%s%.*s", tag, digits, ".....");
}

// One of our own fields, after those of the standard. These have no fixed place,
// so without a value, or with one that needs more digits, the whole field is left out.
void appendOwn(Writer &writer, const char *tag, int digits, bool visible, uint32_t value)
{
    const uint32_t limit = digits == 2 ? 100 : digits == 3 ? 1000 : 10000;
    if (visible && value < limit)
        writer.appendFormat("%s%0*" PRIu32, tag, digits, value);
}

void appendWhole(Writer &writer, const char *tag, int digits, bool visible, float value)
{
    uint32_t whole;
    if (visible && detail::roundWhole(value, whole))
        appendOwn(writer, tag, digits, true, whole);
}

// Three characters, down to -99.
void appendOwnFahrenheit(Writer &writer, const char *tag, bool visible, float celsius)
{
    const int32_t field = visible ? fahrenheitField(celsius) : 0;
    if (field < 0)
        writer.appendFormat("%s%03" PRId32, tag, field);
    else
        appendOwn(writer, tag, 3, visible, field);
}

unsigned int voltageField(float voltage)
{
    if (!std::isfinite(voltage) || voltage < 0.0F)
        voltage = 0.0F;
    if (voltage > 99.99F)
        voltage = 99.99F;
    return static_cast<unsigned int>(std::round(voltage * 100.0F));
}

} // namespace

size_t formatAprs(const WeatherData &data, float altitude, char *out, size_t capacity)
{
    Writer writer(out, capacity);
    const uint32_t active = data.visable;

    // 001 to 360 clockwise from north. 000 would mean an unknown direction.
    uint32_t whole;
    if ((active & WX_WIND_DIR) && data.winddirection < 361.0F && detail::roundWhole(data.winddirection, whole))
        writer.appendFormat("%03" PRIu32 "/", whole == 0 || whole > 360 ? 360 : whole);
    else
        writer.append(".../");

    appendField(writer, "", 3, active & WX_WIND_SPD, unsignedField(std::round(data.windspeed * mphPerKmh)));
    appendField(writer, "g", 3, (active & (WX_WIND_SPD | WX_WIND_GUST)) == (WX_WIND_SPD | WX_WIND_GUST),
                unsignedField(std::round(data.windgust * mphPerKmh)));

    if ((active & WX_TEMP) && data.temperature < 537.0F)
    {
        writer.appendFormat("t%03" PRId32, fahrenheitField(data.temperature));
    }
    else
        writer.append("t...");

    appendField(writer, "r", 3, active & WX_RAIN, unsignedField(std::round((data.rain * 100.0F) / 25.4F)));
    appendField(writer, "p", 3, active & WX_RAIN24HR, unsignedField(std::round((data.rain24hr * 100.0F) / 25.4F)));
    appendField(writer, "P", 3, active & WX_RAIN_GMT, unsignedField(std::round((data.rainmidnight * 100.0F) / 25.4F)));

    // h has two digits and 00 is 100 percent, so the lowest is 01. H has three,
    // in tenths.
    const float humidity = data.humidity > 100.0F ? 100.0F : data.humidity;
    if (active & WX_HUMIDITY)
        writer.appendFormat("h%02" PRIu32, unsignedField(std::round(std::max(humidity, 1.0F))) % 100);
    else
        writer.append("h..");

    double pressure = 0;
    if (active & WX_BARO)
    {
        if ((active & WX_TEMP) && data.temperature > -273.15F && data.temperature < 537.0F)
        {
            const float lapse = 0.0065f * altitude;
            const float mslPressure = data.barometric * std::pow(1.0f - lapse / (data.temperature + lapse + 273.15f), -5.257f);
            pressure = mslPressure * 10.0f;
        }
        else
        {
            pressure = standardMslPressurePa(data.barometric, altitude) / 10.0;
        }
    }
    appendField(writer, "b", 5, active & WX_BARO, unsignedField(std::round(pressure)));

    // L up to 999, l from 1000 to 1999. More has no field.
    if ((active & WX_LUMINOSITY) && detail::roundWhole(data.solar, whole) && whole < 2000)
        appendField(writer, whole < 1000 ? "L" : "l", 3, true, whole % 1000);

    // Our own field in millimetres. The one of the standard is the last of all.
    appendWhole(writer, "S", 3, active & WX_SNOW, data.snow);
    appendOwnFahrenheit(writer, "m", active & WX_SOIL_TEMP, data.soil_temp);
    // Tenths, and 999 is also 100 percent.
    const uint32_t moisture = unsignedField(std::round(std::min(data.soil_moisture, 100.0F) * 10));
    appendOwn(writer, "M", 3, active & WX_SOIL_MOISTURE, moisture == 1000 ? 999 : moisture);
    appendOwnFahrenheit(writer, "w", active & WX_WATER_TEMP, data.water_temp);
    // Usually three digits. The reader looks whether a fourth follows.
    appendWhole(writer, "W", data.water_tds < 999.5F ? 3 : 4, active & WX_WATER_TDS, data.water_tds);
    appendWhole(writer, "v", 3, active & WX_WATER_LEVEL, data.water_level);
    appendWhole(writer, "d", 3, active & WX_PM25, data.pm25);
    appendWhole(writer, "D", 3, active & WX_PM100, data.pm100);
    const bool highCo2 = data.co2 >= 9999.5F;
    appendWhole(writer, highCo2 ? "X" : "x", 4, active & WX_CO2, highCo2 ? data.co2 / 10 : data.co2);
    appendWhole(writer, "F", 4, active & WX_CH2O, data.ch2o);
    appendWhole(writer, "o", 4, active & WX_TVOC, data.tvoc);
    appendWhole(writer, "u", 2, active & WX_UV, data.uv);
    appendOwn(writer, "n", 3, active & WX_SOUND, unsignedField(std::round(data.sound)));

    if (active & WX_TEMP)
    {
        double scaled = (data.temperature * 9.0F / 5.0F) + 32.0F;
        scaled *= 50.0F;
        const int32_t tempF = signedField(std::round(scaled));
        // -199.98 to 199.98 F. Beyond, only t has the temperature.
        if (tempF < 0 && tempF > -10000)
            writer.appendFormat("T-%03" PRIu32, 0u - static_cast<uint32_t>(tempF));
        else
            appendOwn(writer, "T", 4, tempF >= 0, tempF);
    }

    if (active & WX_HUMIDITY)
        writer.appendFormat("H%03" PRIu32, unsignedField(humidity > 99.9F ? 999.0F : std::round(humidity * 10.0F)));

    if (active & WX_VBAT)
        writer.appendFormat("B%04u", voltageField(data.vbat));

    if (active & WX_IBAT)
    {
        const double milliampere = std::round(data.ibat * 1000.0);
        // The sign has a place of its own.
        appendOwn(writer, milliampere < 0 ? "I-" : "I", 4, std::isfinite(milliampere), unsignedField(std::fabs(milliampere)));
    }

    if (active & WX_VSOLAR)
        writer.appendFormat("V%04u", voltageField(data.vsolar));

    // Snow in inches. Our older firmware takes a second s for the end of the
    // report and would lose every field behind it.
    appendWhole(writer, "s", 3, (active & WX_SNOW) && data.snow > -0.5F, data.snow / 25.4F);

    return writer.size();
}

} // namespace fw::wx
