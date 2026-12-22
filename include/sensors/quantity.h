#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

// The one place for what a sensor row measures. Every quantity has one unit in the whole
// firmware. A driver converts to it, and only a protocol converts from it.
namespace fw::sensor {

// Two rows can stand for each other if they have the same unit, whatever their types.
enum class Unit : uint8_t {
    None, Ppm, MicrogramPerM3, Celsius, RelativeHumidity, Hectopascal, KilometrePerHour, Degree, Millimetre,
    WattPerM2, VolumePercent, LitrePerMinute, Volt, Ampere, Watt, WattHour, Hertz, Percent, Decibel
};

// UTF-8, at most 7 bytes, since a row has room for 9.
constexpr const char *unitText(Unit unit)
{
    switch (unit)
    {
    case Unit::None: return "";
    case Unit::Ppm: return "ppm";
    case Unit::MicrogramPerM3: return "\302\265g/m\302\263";
    case Unit::Celsius: return "\302\260C";
    case Unit::RelativeHumidity: return "%RH";
    case Unit::Hectopascal: return "hPa";
    case Unit::KilometrePerHour: return "km/h";
    case Unit::Degree: return "\302\260";
    case Unit::Millimetre: return "mm";
    case Unit::WattPerM2: return "W/m\302\262";
    case Unit::VolumePercent: return "%VWC";
    case Unit::LitrePerMinute: return "L/min";
    case Unit::Volt: return "V";
    case Unit::Ampere: return "A";
    case Unit::Watt: return "W";
    case Unit::WattHour: return "Wh";
    case Unit::Hertz: return "Hz";
    case Unit::Percent: return "%";
    case Unit::Decibel: return "dB";
    }
    return "";
}

struct Quantity {
    const char *name; // The usual name of a row.
    Unit unit;
    uint8_t digits; // After the point, for people.
    // What can be true. A value outside is still sent, but the page marks it.
    float min = -std::numeric_limits<float>::infinity(), max = std::numeric_limits<float>::infinity();

    constexpr bool inRange(double value) const { return value >= min && value <= max; }
};

// By the number of the type in the settings, the SENSOR_ values of sensor.h.
inline constexpr Quantity quantities[] = {
    {"", Unit::None, 2},
    {"Co2", Unit::Ppm, 0, 0, 40000},
    {"CH2O", Unit::MicrogramPerM3, 0, 0, 60000},
    {"TVOC", Unit::MicrogramPerM3, 0, 0, 60000},
    {"PM2.5", Unit::MicrogramPerM3, 0, 0, 10000},
    {"PM10.0", Unit::MicrogramPerM3, 0, 0, 10000},
    {"Temperature", Unit::Celsius, 2, -60, 125},
    {"Humidity", Unit::RelativeHumidity, 1, 0, 105},
    {"Pressure", Unit::Hectopascal, 2, 300, 1100},
    {"WindSpeed", Unit::KilometrePerHour, 1, 0, 400},
    {"WindCourse", Unit::Degree, 0, 0, 360},
    {"Rain", Unit::Millimetre, 1, 0},
    {"Luminosity", Unit::WattPerM2, 0, 0, 2000},
    {"SoilTemp", Unit::Celsius, 2, -60, 125},
    {"SoilMoisture", Unit::VolumePercent, 1, 0, 100},
    {"WaterTemp", Unit::Celsius, 2, -60, 125},
    {"WaterTDS", Unit::Ppm, 0, 0, 50000},
    {"WaterLevel", Unit::Millimetre, 0, 0, 100000},
    {"WaterFlow", Unit::LitrePerMinute, 2, 0},
    {"Voltage", Unit::Volt, 2, -1000, 1000},
    {"Current", Unit::Ampere, 3, -1000, 1000}, // A small load needs the thousandths.
    {"Power", Unit::Watt, 3, -1e6, 1e6},
    {"Energy", Unit::WattHour, 0, 0},
    {"Frequency", Unit::Hertz, 1, 0, 1000},
    {"PF", Unit::None, 2, -1, 1},
    {"Satellite", Unit::None, 0, 0, 100},
    {"HDOP", Unit::None, 2, 0, 100},
    {"Battery", Unit::Volt, 2, 0, 100},
    {"BattLevel", Unit::Percent, 0, 0, 100},
    {"UV", Unit::None, 0, 0, 20},
    {"Sound", Unit::Decibel, 0, 0, 200},
    {"Snow", Unit::Millimetre, 0, 0, 5000},
    {"Other", Unit::None, 2}, // Name and unit of the user. No weather field takes it.
};
inline constexpr size_t quantityCount = sizeof(quantities) / sizeof(quantities[0]);

// A type that this version does not know counts as none.
constexpr const Quantity &quantityOf(uint16_t type)
{
    return quantities[type < quantityCount ? type : 0];
}

} // namespace fw::sensor
