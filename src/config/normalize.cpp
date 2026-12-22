#include "normalize.h"

#include "config.h"
#include "sensor.h"
#include "sensors/raw_inputs.h"
#include "weather/data.h"
#include <cmath>
#include <cstring>
#include <strings.h>

namespace fw::settings {
namespace {

using sensor::Unit;

// new number = factor * old number + constant
struct Scale
{
    double factor = 1, constant = 0;
};

constexpr double milli = 0.001;

struct KnownText
{
    const char *text;
    Unit unit;
    Scale scale{};
};

// What people and older versions have written for a unit, in ASCII capitals or not.
constexpr KnownText knownTexts[] = {
    {"C", Unit::Celsius},
    {"degC", Unit::Celsius},
    {"F", Unit::Celsius, {5 / 9.0, -160 / 9.0}},
    {"\302\260F", Unit::Celsius, {5 / 9.0, -160 / 9.0}},
    {"RH", Unit::RelativeHumidity},
    {"%", Unit::RelativeHumidity},
    {"%", Unit::VolumePercent},
    {"hPa(mBar)", Unit::Hectopascal},
    {"mBar", Unit::Hectopascal},
    {"kPh", Unit::KilometrePerHour},
    {"m/s", Unit::KilometrePerHour, {3.6}},
    {"mph", Unit::KilometrePerHour, {1.609344}},
    {"knots", Unit::KilometrePerHour, {1.852}},
    {"\316\274g/m\302\263", Unit::MicrogramPerM3}, // With the Greek letter.
    {"ug/m3", Unit::MicrogramPerM3},
    {"W/m\302\263", Unit::WattPerM2},
    {"W/m2", Unit::WattPerM2},
    {"W/m3", Unit::WattPerM2},
    {"mV", Unit::Volt, {milli}},
    {"mA", Unit::Ampere, {milli}},
    {"uA", Unit::Ampere, {milli * milli}},
    {"mW", Unit::Watt, {milli}},
    {"kW", Unit::Watt, {1000}},
    {"kWh", Unit::WattHour, {1000}},
    // The old page showed its UTF-8 as Thai letters (code page 874), and a row kept 9 bytes.
    {"\340\270\242\340\270\220C", Unit::Celsius},
    {"\340\270\242\340\270\220", Unit::Degree},
    {"\340\270\256\340\270\234g/m", Unit::MicrogramPerM3},
    {"W/m\340\270\242\340\270\223", Unit::WattPerM2},
};

// Without the spaces around it and a point at its end.
struct Trimmed
{
    char text[sizeof(SensorInfo::unit)];

    explicit Trimmed(const char *unit)
    {
        while (*unit == ' ')
            ++unit;
        strlcpy(text, unit, sizeof(text));
        size_t length = strlen(text);
        while (length && (text[length - 1] == ' ' || text[length - 1] == '.'))
            text[--length] = 0;
    }
    bool empty() const { return !*text; }
};

// How the text gives the unit, or null if it means something else.
const Scale *scaleOf(const Trimmed &text, Unit unit)
{
    static constexpr Scale same{};
    if (!strcasecmp(text.text, sensor::unitText(unit)))
        return &same;
    for (const KnownText &known : knownTexts)
        if (known.unit == unit && !strcasecmp(text.text, known.text))
            return &known.scale;
    return nullptr;
}

// The type that belongs to each field of the weather report, in the order of the WX_ flags.
constexpr uint16_t fieldTypes[] = {
    SENSOR_WIND_DIR, SENSOR_WIND_SPD, SENSOR_WIND_SPD, SENSOR_TEMPERATURE, SENSOR_RAIN, SENSOR_RAIN, SENSOR_RAIN,
    SENSOR_HUMIDITY, SENSOR_PRESSURE, SENSOR_LUMINOSITY, SENSOR_SNOW, SENSOR_SOIL_TEMPERATURE, SENSOR_SOIL_MOISTURE,
    SENSOR_WATER_TEMPERATURE, SENSOR_WATER_TDS, SENSOR_WATER_LEVEL, SENSOR_PM25, SENSOR_PM100, SENSOR_CO2, SENSOR_CH2O,
    SENSOR_TVOC, SENSOR_UV, SENSOR_SOUND, SENSOR_BAT_VOLTAGE, SENSOR_CURRENT, SENSOR_VOLTAGE};
constexpr unsigned currentField = 24; // I, the only one that took another unit: mA.
static_assert(sizeof(fieldTypes) / sizeof(fieldTypes[0]) == WX_SENSOR_NUM && WX_IBAT == 1 << currentField);

// The weather fields that send a row.
struct Fields
{
    bool any = false, current = false, others = false, sameUnit = true;
    uint16_t type = 0; // Of the first one.
};

Fields fieldsOf(const Configuration &settings, unsigned row)
{
    Fields fields;
    for (unsigned i = 0; i < WX_SENSOR_NUM; ++i)
    {
        if (!settings.wx_sensor_enable[i] || settings.wx_sensor_ch[i] != row + 1)
            continue;
        if (!fields.any)
            fields.type = fieldTypes[i];
        fields.any = true;
        (i == currentField ? fields.current : fields.others) = true;
        fields.sameUnit &= sensor::quantityOf(fieldTypes[i]).unit == sensor::quantityOf(fields.type).unit;
    }
    return fields;
}

class Row
{
public:
    Row(SensorInfo &row, const Fields &fields, int version)
        : row_(row), fields_(fields), version_(version), text_(row.unit),
          own_(row.eqns[0] != 0 || row.eqns[1] != 1 || row.eqns[2] != 0),
          raw_(sensor::givesRawNumber(row.port, row.type)), a_(row.eqns[0]), b_(row.eqns[1]), c_(row.eqns[2])
    {
    }

    // Returns what the telemetry channels have to make up for.
    Scale normalize(uint8_t &note)
    {
        if (row_.type >= sensor::quantityCount)
            return {};
        convertInput();
        if (!unitKnown_)
            findUnit();
        a_ *= scale_.factor;
        b_ *= scale_.factor;
        c_ = c_ * scale_.factor + scale_.constant;
        // What the weather report sends for the same reading. Field I took the number as mA.
        const double current = version_ == 0 ? milli : 1;
        if ((fields_.current && scale_.factor != current) || (fields_.others && scale_.factor != 1) ||
            (fields_.any && scale_.constant != 0))
            name(SensorNote::NumberChanged);
        store();
        char unit[unitBytes + 1];
        if (copyUnit(unit, keepText_ ? row_.unit : sensor::unitText(sensor::quantityOf(row_.type).unit)))
            name(SensorNote::UnitCut);
        strcpy(row_.unit, unit);
        note = static_cast<uint8_t>(note_);
        return scale_;
    }

    // For a file whose units are right already.
    void normalizeCounter(uint8_t &note)
    {
        if (row_.port != PORT_CNT_0 && row_.port != PORT_CNT_1)
            return;
        note_ = static_cast<SensorNote>(note);
        convertCounter();
        store();
        note = static_cast<uint8_t>(note_);
    }

private:
    void store()
    {
        row_.eqns[0] = a_;
        row_.eqns[1] = b_;
        row_.eqns[2] = c_;
    }

    void name(SensorNote note)
    {
        if (note_ == SensorNote::None || note < note_)
            note_ = note;
    }

    // The driver now gives factor * x + constant instead of x. The number of the row stays.
    void newReading(double factor, double constant = 0)
    {
        const double p = 1 / factor, q = -constant / factor; // old x = p * new x + q
        c_ += b_ * q + a_ * q * q;
        b_ = p * (b_ + 2 * a_ * q);
        a_ *= p * p;
    }

    void convertInput()
    {
        switch (row_.port)
        {
        case PORT_ADC:
            if (row_.enable && raw_ && !adcGave(row_.type))
                name(SensorNote::NumberChanged); // It sends something for the first time.
            break;
        case PORT_INA219_I2C0:
        case PORT_INA219_I2C1:
            if (version_ == 0 && (row_.type == SENSOR_CURRENT || row_.type == SENSOR_POWER))
                convertIna219();
            break;
        case PORT_ADS1115_I2C0:
        case PORT_ADS1115_I2C1:
            if (row_.type != SENSOR_VOLTAGE) // From counts to V.
                newReading((row_.port == PORT_ADS1115_I2C0 ? 2.048 : 4.096) / 32768);
            break;
        case PORT_CCS811_I2C0:
        case PORT_CCS811_I2C1:
            if (row_.type == SENSOR_TVOC) // From ppb to ug/m3.
            {
                const bool own = row_.eqns[1] != 1;
                replaceReading(4.5, 0, own);
                // This text was only what the chip gives. Another one is that of an own factor.
                unitKnown_ = !own || !strcasecmp(text_.text, "ppb");
            }
            break;
        case PORT_BATTERY:
            if (row_.type == SENSOR_BAT_VOLTAGE)
                convertBattery();
            break;
        case PORT_CNT_0:
        case PORT_CNT_1:
            convertCounter();
            break;
        default:
            break;
        }
    }

    void convertCounter()
    {
        if (row_.type != SENSOR_RAIN)
        {
            if (row_.samplerate) // From pulses per read to pulses per second.
                newReading(1.0 / row_.samplerate);
            else // It was read as often as the worker had time.
                name(SensorNote::NumberChanged);
        }
        else if (a_ != 0 || c_ != 0) // Added at every read, whether a drop came or not.
        {
            a_ = c_ = 0;
            name(SensorNote::NumberChanged);
        }
    }

    // It gave mA and mW. The text or the size of the factor tells whether the row did too.
    void convertIna219()
    {
        newReading(milli);
        const Unit unit = sensor::quantityOf(row_.type).unit;
        const Scale *known = scaleOf(text_, unit);
        if (known && known->factor != 1)
            scale_ = *known;
        else
        {
            // A 300 A shunt of 75 mV needs 0.4 to give A, so the limit is not lower.
            const bool gaveMilli = std::fabs(row_.eqns[1]) >= 0.5f;
            if (gaveMilli)
                scale_.factor = milli;
            if (gaveMilli || !known)
                name(SensorNote::UnitGuessed);
        }
        unitKnown_ = true;
    }

    // A reading that was wrong. With an own factor the user has put it right already.
    void replaceReading(double factor, double constant, bool own)
    {
        if (own)
        {
            newReading(factor, constant);
            name(SensorNote::Unconverted);
        }
        else
        {
            // The equation is one for the wrong number, and that was all it knew.
            a_ /= factor;
            c_ *= factor;
            name(SensorNote::NumberChanged);
        }
    }

    // Older versions had no value for the other types.
    static bool adcGave(uint16_t type)
    {
        return type == SENSOR_VOLTAGE || type == SENSOR_CURRENT || type == SENSOR_POWER || type == SENSOR_BAT_VOLTAGE;
    }

    void convertBattery()
    {
        // A factor that only turns V into the unit of the text corrects nothing.
        const Scale *known = scaleOf(text_, Unit::Volt);
        [[maybe_unused]] const bool own = own_ && (a_ != 0 || c_ != 0 || std::fabs(b_ * (known ? known->factor : 1) - 1) > 1e-6);
#if defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS)
        // The row had 204.08 mV for a volt and 0.285 V more. See batteryVolts().
        constexpr double factor = 204.08 / 201.15357;
        replaceReading(factor, -0.285 * factor, own);
#elif defined(BUOY)
        replaceReading(595.24 * 0.0028, 0, own);
#endif
    }

    void findUnit()
    {
        const Unit unit = sensor::quantityOf(row_.type).unit;
        const Scale *known = scaleOf(text_, unit);
        if (!raw_)
        {
            // The driver knows the unit, so without an equation the text was only a label.
            if (!own_ || text_.empty())
                return;
            if (known)
                scale_ = *known;
            else
                keep();
            return;
        }
        if (known && !text_.empty())
        {
            scale_ = *known;
            return;
        }
        if (!fields_.any)
        {
            if (text_.empty())
                return;
            if (sensor::givesRawNumber(row_.port, SENSOR_OTHER) && row_.type != SENSOR_OTHER)
                row_.type = SENSOR_OTHER;
            keep();
            return;
        }
        const Unit sent = sensor::quantityOf(fields_.type).unit;
        if (!fields_.sameUnit)
            keep();
        else if (sent != unit)
            followField(sent);
        else if (text_.empty())
            assumeCurrent();
        else
            keep();
    }

    // The number went out as the quantity of the field, so that is what the row measures.
    void followField(Unit sent)
    {
        if (!sensor::givesRawNumber(row_.port, fields_.type))
        {
            keep();
            return;
        }
        row_.type = fields_.type;
        name(SensorNote::TypeChanged);
        if (text_.empty())
            assumeCurrent();
        else if (const Scale *known = scaleOf(text_, sent))
            scale_ = *known;
        else
            name(SensorNote::Unconverted);
    }

    void assumeCurrent()
    {
        if (!fields_.current || version_ != 0)
            return;
        scale_.factor = milli;
        name(SensorNote::UnitGuessed);
    }

    void keep()
    {
        keepText_ = true;
        name(SensorNote::Unconverted);
    }

    SensorInfo &row_;
    const Fields fields_;
    const int version_;
    const Trimmed text_;
    const bool own_, raw_;
    double a_, b_, c_;
    Scale scale_;
    bool unitKnown_ = false, keepText_ = false;
    SensorNote note_ = SensorNote::None;
};

// The number of the row is now scale.factor times what it was, plus the constant.
void adjustChannels(const Scale &scale, unsigned row, const uint8_t (&sensor)[5], float (&factor)[5], float (&offset)[5])
{
    for (unsigned i = 0; i < 5; ++i)
    {
        if (sensor[i] != row + 1)
            continue;
        const double back = factor[i] / scale.factor;
        offset[i] = offset[i] - back * scale.constant;
        factor[i] = back;
    }
}

} // namespace

bool copyUnit(char *out, const char *unit)
{
    size_t length = strlen(unit);
    const bool cut = length > unitBytes;
    if (cut)
        for (length = unitBytes; length && (static_cast<uint8_t>(unit[length]) & 0xc0) == 0x80;)
            --length;
    memcpy(out, unit, length);
    out[length] = 0;
    return cut;
}

void normalizeSettings(Configuration &settings, int version, uint16_t markedRows)
{
    static_assert(SENSOR_NUMBER <= 16);
    if (version >= sensorUnitsVersion)
        return;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (version == 2)
        {
            Row(settings.sensor[i], {}, version).normalizeCounter(settings.sensor_notes[i]);
            continue;
        }
        if (version == 0 && (markedRows >> i & 1))
        {
            // Converted already, but older firmware may have rounded or changed it since.
            settings.sensor_notes[i] = static_cast<uint8_t>(SensorNote::CameBack);
            continue;
        }
        const Scale scale = Row(settings.sensor[i], fieldsOf(settings, i), version).normalize(settings.sensor_notes[i]);
        if (scale.factor == 1 && scale.constant == 0)
            continue;
        adjustChannels(scale, i, settings.trk_tlm_sensor, settings.trk_tlm_factor, settings.trk_tlm_offset);
        adjustChannels(scale, i, settings.digi_tlm_sensor, settings.digi_tlm_factor, settings.digi_tlm_offset);
        adjustChannels(scale, i, settings.igate_tlm_sensor, settings.igate_tlm_factor, settings.igate_tlm_offset);
    }
}

} // namespace fw::settings
