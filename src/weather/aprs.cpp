#include "format.h"
#include "pressure.h"
#include "writer.h"

#include <cmath>
#include <cinttypes>

namespace fw::wx {
namespace {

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

unsigned int voltageField(float voltage)
{
    if (!std::isfinite(voltage) || voltage < 0.0F)
        voltage = 0.0F;
    if (voltage > 99.99F)
        voltage = 99.99F;
    return static_cast<unsigned int>(std::round(voltage * 100.0F));
}

} // namespace

size_t formatAprs(const WeatherData &data, float altitude, char *out, size_t capacity,
                  NegativeTemperature negative)
{
    Writer writer(out, capacity);
    const uint32_t active = data.visable;

    if ((active & WX_WIND_DIR) && data.winddirection < 361)
        writer.appendFormat("%03u/", static_cast<unsigned int>(data.winddirection));
    else
        writer.append(".../");

    if (active & WX_WIND_SPD)
        writer.appendFormat("%03" PRIu32, unsignedField(std::round(data.windspeed * 0.621)));
    else
        writer.append("...");

    if ((active & (WX_WIND_SPD | WX_WIND_GUST)) == (WX_WIND_SPD | WX_WIND_GUST))
        writer.appendFormat("g%03" PRIu32, unsignedField(std::round(data.windgust * 0.621)));
    else
        writer.append("g...");

    if ((active & WX_TEMP) && data.temperature < 537.0F)
    {
        const float tempF = std::round((data.temperature * 9 / 5) + 32);
        // The legacy unsigned cast differs on Xtensa and RISC-V below 0 F.
        const uint32_t field = tempF < 0 && negative == NegativeTemperature::WrapAsUnsigned
                               ? static_cast<uint32_t>(signedField(tempF))
                               : unsignedField(tempF);
        writer.appendFormat("t%03" PRIu32, field);
    }
    else
        writer.append("t...");

    if (active & WX_RAIN)
        writer.appendFormat("r%03" PRIu32, unsignedField(std::round((data.rain * 100.0F) / 25.4F)));
    else
        writer.append("r...");

    if (active & WX_RAIN24HR)
        writer.appendFormat("p%03" PRIu32, unsignedField(std::round((data.rain24hr * 100.0F) / 25.4F)));
    else
        writer.append("p...");

    if (active & WX_RAIN_GMT)
        writer.appendFormat("P%03" PRIu32, unsignedField(std::round((data.rainmidnight * 100.0F) / 25.4F)));
    else
        writer.append("P...");

    // h has two digits and 00 is 100 percent. H has three, in tenths.
    const float humidity = data.humidity > 100.0F ? 100.0F : data.humidity;
    if (active & WX_HUMIDITY)
        writer.appendFormat("h%02" PRIu32, unsignedField(std::round(humidity)) % 100);
    else
        writer.append("h..");

    if (active & WX_BARO)
    {
        if ((active & WX_TEMP) && data.temperature > -273.15F && data.temperature < 537.0F)
        {
            const float lapse = 0.0065f * altitude;
            const float mslPressure = data.barometric * std::pow(1.0f - lapse / (data.temperature + lapse + 273.15f), -5.257f);
            writer.appendFormat("b%05" PRIu32, unsignedField(mslPressure * 10.0f));
        }
        else
        {
            writer.appendFormat("b%05" PRIu32, unsignedField(standardMslPressurePa(data.barometric, altitude) / 10.0));
        }
    }
    else
        writer.append("b.....");

    if (active & WX_LUMINOSITY)
    {
        if (data.solar < 1000)
            writer.appendFormat("L%03u", static_cast<unsigned int>(data.solar));
        else
            writer.appendFormat("l%03u", static_cast<unsigned int>(data.solar) - 1000);
    }

    if (active & WX_SNOW)
        writer.appendFormat("S%03u", static_cast<unsigned int>(data.snow));

    if (active & WX_SOIL_TEMP)
        writer.appendFormat("m%03" PRIu32, static_cast<uint32_t>(signedField(std::round((data.soil_temp * 9 / 5) + 32))));

    if (active & WX_SOIL_MOISTURE)
        writer.appendFormat("M%03" PRIu32, unsignedField(std::round(data.soil_moisture * 10)));

    if (active & WX_WATER_TEMP)
        writer.appendFormat("w%03" PRIu32, static_cast<uint32_t>(signedField(std::round((data.water_temp * 9 / 5) + 32))));

    if (active & WX_WATER_TDS)
        writer.appendFormat("W%03u", static_cast<unsigned int>(data.water_tds));

    if (active & WX_WATER_LEVEL)
        writer.appendFormat("v%03u", static_cast<unsigned int>(data.water_level));

    if (active & WX_PM25)
        writer.appendFormat("d%03u", static_cast<unsigned int>(data.pm25));

    if (active & WX_PM100)
        writer.appendFormat("D%03u", static_cast<unsigned int>(data.pm100));

    if (active & WX_CO2)
    {
        if (data.co2 < 10000)
            writer.appendFormat("x%04" PRIu32, data.co2);
        else
            writer.appendFormat("X%04" PRIu32, data.co2 / 10);
    }

    if (active & WX_CH2O)
        writer.appendFormat("F%04u", static_cast<unsigned int>(data.ch2o));

    if (active & WX_TVOC)
        writer.appendFormat("o%04u", static_cast<unsigned int>(data.tvoc));

    if (active & WX_UV)
        writer.appendFormat("u%02u", static_cast<unsigned int>(data.uv));

    if (active & WX_SOUND)
        writer.appendFormat("n%03" PRIu32, unsignedField(std::round(data.sound)));

    if (active & WX_TEMP)
    {
        double scaled = (data.temperature * 9.0F / 5.0F) + 32.0F;
        scaled *= 50.0F;
        const int32_t tempF = signedField(std::round(scaled));
        if (tempF < 0)
            writer.appendFormat("T-%03" PRIu32, 0u - static_cast<uint32_t>(tempF));
        else
            writer.appendFormat("T%04" PRId32, tempF);
    }

    if (active & WX_HUMIDITY)
        writer.appendFormat("H%03" PRIu32, unsignedField(humidity > 99.9F ? 999.0F : humidity * 10.0F));

    if (active & WX_VBAT)
        writer.appendFormat("B%04u", voltageField(data.vbat));

    if (active & WX_IBAT)
    {
        float current = std::isfinite(data.ibat) ? data.ibat : 0.0F;
        if (current > 9999.0F)
            current = 9999.0F;
        if (current < -9999.0F)
            current = -9999.0F;

        const int mA = static_cast<int>(std::round(current));
        if (mA < 0)
            writer.appendFormat("I-%04d", -mA);
        else
            writer.appendFormat("I%04d", mA);
    }

    if (active & WX_VSOLAR)
        writer.appendFormat("V%04u", voltageField(data.vsolar));

    return writer.size();
}

} // namespace fw::wx
