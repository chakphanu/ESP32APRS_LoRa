// Files with sensor rows of older firmware: when they are converted, saved and left alone.
// The numbers of the rows are in old_rows.cpp.
#include "config.h"
#include "LITTLEFS.h"
#include "config/pin_uses.h"
#include "normalize.h"
#include "sensors/quantity.h"
#include "sensors/raw_inputs.h"
#include "weather/data.h"
#include <ArduinoJson.h>
#include <cfloat>
#include <cmath>
#include <limits>
#include <memory>
#include <string>

fs::LITTLEFSFS LITTLEFS;
using namespace fw::settings;

#ifdef TEST_FACTORY_CONFIG
#include <ctime>
#if defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS) || defined(BUOY)
#define FACTORY_BATTERY_CHANGED true
#else
#define FACTORY_BATTERY_CHANGED false
#endif
Configuration config;
#endif

namespace {

constexpr const char *primary = "/default.cfg";
constexpr const char *backup = "/last.cfg";
constexpr const char *stage = "/last.tmp";

using Settings = std::unique_ptr<Configuration>;

Settings empty()
{
    return Settings(new Configuration{});
}

std::string stored(const Configuration &settings)
{
    // A converted configuration needs its source file to preserve other products' keys.
    if (!settings.keep_absent_keys)
        LITTLEFS = {};
    assert(saveConfiguration(primary, settings));
    return LITTLEFS.files.at(primary);
}

// The same settings as an older version has written them, or a newer one.
constexpr int thisVersion = 3;
static_assert(thisVersion == sensorUnitsVersion);

std::string withKey(std::string file, int number)
{
    const std::string key = "\"sensorUnits\":" + std::to_string(thisVersion) + ",";
    const size_t at = file.find(key);
    assert(at != std::string::npos);
    return file.replace(at, key.size(), number ? "\"sensorUnits\":" + std::to_string(number) + "," : "");
}

std::string oldFile(const Configuration &settings)
{
    std::string file = withKey(stored(settings), 0);
    for (const SensorInfo &row : settings.sensor)
    {
        // Without the mark, and with a text that this version would cut.
        const size_t mark = file.find("\302\240\""), begin = file.rfind('"', mark) + 1;
        assert(mark != std::string::npos);
        file.replace(begin, mark + 2 - begin, row.unit);
    }
    return file;
}

struct Loaded
{
    Settings settings;
    bool converted;
};

Loaded load(const char *path = primary)
{
    Loaded result{empty(), true};
    const LoadResult file = loadConfiguration(path, *result.settings);
    assert(file);
    result.converted = file.converted;
    return result;
}

Loaded loadOld(const Configuration &settings)
{
    const std::string file = oldFile(settings);
    LITTLEFS = {};
    LITTLEFS.files[primary] = file;
    Loaded result = load();
    // A load alone never writes.
    assert(LITTLEFS.files.size() == 1 && LITTLEFS.files.at(primary) == file);
    return result;
}

void setRow(Configuration &settings, unsigned row, uint8_t port, uint16_t type, float a, float b, float c, const char *unit)
{
    SensorInfo &info = settings.sensor[row];
    info.enable = true;
    info.port = port;
    info.type = type;
    info.eqns[0] = a;
    info.eqns[1] = b;
    info.eqns[2] = c;
    strcpy(info.unit, unit);
}

// The reviewers' rows: mA by the text, by the factor, and what cannot be known.
Settings mixed()
{
    Settings settings = empty();
    setRow(*settings, 0, PORT_INA219_I2C0, SENSOR_CURRENT, 0, 1.02f, 5, "mA");
    setRow(*settings, 1, PORT_INA219_I2C1, SENSOR_POWER, 0, 0.001f, 0, "W");
    setRow(*settings, 2, PORT_PZEM, SENSOR_CURRENT, 0, 1000, 20, "mA");
    setRow(*settings, 3, PORT_ADS1115_I2C0, SENSOR_SOIL_MOISTURE, 1e-7f, 0.005f, 5, "%");
    setRow(*settings, 4, PORT_CCS811_I2C0, SENSOR_TVOC, 0, 1, 0, "ppb");
    setRow(*settings, 5, PORT_MODBUS_16, SENSOR_VOLTAGE, 0, 0.05f, 0, "psi");
    setRow(*settings, 6, PORT_MODBUS_16, SENSOR_TEMPERATURE, 0, 0.1f, 0, "F");
    settings->wx_sensor_enable[3] = true;
    settings->wx_sensor_ch[3] = 7;
    for (unsigned i = 0; i < 5; ++i)
    {
        settings->trk_tlm_sensor[i] = i + 1;
        settings->digi_tlm_sensor[i] = 7;
        settings->trk_tlm_offset[i] = settings->digi_tlm_offset[i] = 2.5f * i;
        settings->trk_tlm_factor[i] = settings->digi_tlm_factor[i] = settings->igate_tlm_factor[i] = 1;
    }
    return settings;
}

// Each file here loads as the same settings, and saving them ends the conversion.
void expectConverted(const std::string &wanted, bool converted)
{
    const Loaded loaded = load();
    assert(loaded.converted == converted);
    LITTLEFS.limit = std::string::npos;
    assert(saveConfiguration(primary, *loaded.settings));
    assert(LITTLEFS.files.at(primary) == wanted && LITTLEFS.files.at(backup) == wanted);
    assert(!load().converted);
}

void testRepeats()
{
    const std::string old = oldFile(*mixed());
    LITTLEFS = {};
    LITTLEFS.files[primary] = old;
    Loaded loaded = load();
    assert(loaded.converted);
    const std::string wanted = stored(*loaded.settings);
    assert(wanted.find("\"sensorUnits\":" + std::to_string(thisVersion)) != std::string::npos);

    // Loading twice, also into the settings of the first time, as a reload does.
    LITTLEFS = {};
    LITTLEFS.files[primary] = old;
    assert(loadConfiguration(primary, *loaded.settings).converted);
    assert(stored(*loaded.settings) == wanted);

    // The new file does not change any more, and neither does one from a later version.
    for (const int number : {thisVersion, 99})
        for (const bool old : {true, false})
        {
            const std::string text = old ? stored(*mixed()) : wanted;
            LITTLEFS = {};
            LITTLEFS.files[primary] = withKey(text, number);
            const Loaded later = load();
            assert(!later.converted && later.settings->sensor[0].eqns[2] == (old ? 5 : 0.005f));
            assert(old || stored(*later.settings) == wanted);
        }

    // Older firmware drops the keys that it does not know. The marks show that the rows are
    // converted already. They stay as they are, but the user has to look at every one.
    std::string back = withKey(wanted, 0);
    const size_t notes = back.find("\"sensorNotes\":[");
    back.erase(notes, back.find("],", notes) + 2 - notes);
    LITTLEFS = {};
    LITTLEFS.files[primary] = back;
    const Loaded again = load();
    assert(again.converted);
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
    {
        assert(again.settings->sensor_notes[row] == 3);
        again.settings->sensor_notes[row] = loaded.settings->sensor_notes[row];
    }
    assert(stored(*again.settings) == wanted);

    // One row that the user has changed there, or typed in from an old file, is converted.
    const std::string unit = "\"A\302\240\"";
    LITTLEFS = {};
    LITTLEFS.files[primary] = std::string(back).replace(back.find(unit), unit.size(), "\"mA\"");
    const Loaded mixedUp = load();
    assert(mixedUp.settings->sensor_notes[0] != 3 && mixedUp.settings->sensor_notes[1] == 3);

    // An old backup, restored by hand or because the main file is bad.
    LITTLEFS = {};
    LITTLEFS.files[primary] = old;
    LITTLEFS.files[backup] = wanted;
    expectConverted(wanted, true);
    for (const char *bad : {"", "{", "{\"Sensor\":["})
    {
        LITTLEFS = {};
        LITTLEFS.files[primary] = bad;
        LITTLEFS.files[backup] = old;
        expectConverted(wanted, true);
    }
}

void checkCoefficients(const Configuration &settings)
{
    const std::string file = stored(settings);
    const Loaded result = load();
    const Configuration &loaded = *result.settings;
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
        for (unsigned i = 0; i < 3; ++i)
        {
            const float before = settings.sensor[row].eqns[i], after = loaded.sensor[row].eqns[i];
            if (before != after)
            {
                fprintf(stderr, "%.9g became %.9g\n", before, after);
                abort();
            }
        }
    assert(stored(loaded) == file);
}

// A coefficient comes back as the same float, however small a conversion has made it.
void testCoefficients()
{
    stored(*empty());
    Settings settings = load().settings; // With what a load puts in the place of empty names.
    unsigned next = 0;
    const auto add = [&](float value) {
        settings->sensor[next / 3].eqns[next % 3] = value;
        if (++next == SENSOR_NUMBER * 3)
        {
            checkCoefficients(*settings);
            next = 0;
        }
    };
    for (const float value : {0.0f, 1.0f, -1.0f, 0.2f, 0.00018f, 0.00768f, 1.25e-5f, 1.5625e-5f, 9999999.0f, 1e7f, 16777217.0f,
                              4294967296.0f, FLT_MIN, -FLT_MAX, FLT_MAX, FLT_TRUE_MIN})
        add(value);
    for (float value = 0.01f; value < 100; value *= 1.0017f) // What an owner may have, and a thousandth of it.
    {
        add(value);
        add(value / 1000);
    }
    uint32_t seed = 1;
    for (unsigned i = 0; i < 60000; ++i)
    {
        seed = seed * 1664525 + 1013904223;
        const uint32_t bits = seed ^ seed >> 15;
        float value;
        memcpy(&value, &bits, sizeof(value));
        if (std::isfinite(value))
            add(value);
    }
    // Not a number is no number in the file either, and the file stays readable.
    settings = empty();
    settings->sensor[0].eqns[1] = NAN;
    settings->sensor[1].eqns[1] = INFINITY;
    settings->sensor[2].eqns[1] = 0.5f;
    stored(*settings);
    const Loaded odd = load();
    assert(odd.settings->sensor[0].eqns[1] == 0 && odd.settings->sensor[1].eqns[1] == 0 && odd.settings->sensor[2].eqns[1] == 0.5f);

    // The review measured 1.25e-5 for this row, and 1.2e-5 after the next start.
    settings = empty();
    setRow(*settings, 0, PORT_ADC, SENSOR_CURRENT, 0, 0.0125f, 0, "mA");
    settings->wx_sensor_enable[24] = true;
    settings->wx_sensor_ch[24] = 1;
    const Loaded converted = loadOld(*settings);
    assert(converted.converted);
    checkCoefficients(*converted.settings);
}

// The power goes off at any byte of the save after a conversion.
void testPowerLoss()
{
    const std::string old = oldFile(*mixed());
    LITTLEFS = {};
    LITTLEFS.files[primary] = old;
    const std::string wanted = stored(*load().settings);
    for (const std::string &previous : {old, std::string("{")})
        for (size_t size = 0; size <= wanted.size(); size += size + 131 < wanted.size() || size == wanted.size() ? 131 : wanted.size() - size)
        {
            const std::string part = wanted.substr(0, size);
            LITTLEFS = {}; // While the new file is written next to the old one.
            LITTLEFS.files[primary] = old;
            LITTLEFS.files[backup] = previous;
            LITTLEFS.files[stage] = part;
            expectConverted(wanted, true);

            LITTLEFS = {}; // While it is copied over the main file.
            LITTLEFS.files[primary] = part;
            LITTLEFS.files[backup] = wanted;
            expectConverted(wanted, false);
        }
    LITTLEFS = {}; // Between the two.
    LITTLEFS.files[primary] = old;
    LITTLEFS.files[backup] = wanted;
    expectConverted(wanted, true);

    // A save that fails leaves a file that is converted again.
    LITTLEFS = {};
    LITTLEFS.files[primary] = old;
    LITTLEFS.limit = 32;
    const Loaded loaded = load();
    assert(loaded.converted && !saveConfiguration(primary, *loaded.settings));
    assert(LITTLEFS.files.at(primary) == old);
    expectConverted(wanted, true);
}

// An old file, the notes on the page, Checked for one after the other, each with a save, and
// a power cut at any place of it. Only the notes change, and no row is converted again.
void testChecked()
{
    const Settings before = mixed();
    setRow(*before, 7, PORT_ADC, SENSOR_SOIL_MOISTURE, 0, 1, 0, "");
    setRow(*before, 8, PORT_CNT_0, SENSOR_WIND_SPD, 0, 0.24f, 0, "kPh");
    before->sensor[8].samplerate = 0;
    Loaded loaded = loadOld(*before);
    assert(loaded.converted && saveConfiguration(primary, *loaded.settings));
    std::string file = LITTLEFS.files.at(primary);
    const auto withoutNotes = [](std::string text) {
        const size_t at = text.find("\"sensorNotes\":[");
        return text.erase(at, text.find(']', at) - at);
    };
    const std::string values = withoutNotes(file);
    unsigned checked = 0;
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
    {
        loaded = load();
        assert(!loaded.converted);
        if (!loaded.settings->sensor_notes[row])
            continue;
        ++checked;
        loaded.settings->sensor_notes[row] = 0;
        assert(saveConfiguration(primary, *loaded.settings));
        const std::string now = LITTLEFS.files.at(primary);
        assert(now != file && withoutNotes(now) == values);
        for (size_t size = 0; size < now.size(); size += 97)
        {
            const std::string part = now.substr(0, size);
            LITTLEFS = {}; // While the new file is written next to the old one.
            LITTLEFS.files[primary] = LITTLEFS.files[backup] = file;
            LITTLEFS.files[stage] = part;
            expectConverted(file, false);
            LITTLEFS = {}; // While it is copied over the main file.
            LITTLEFS.files[primary] = part;
            LITTLEFS.files[backup] = now;
            expectConverted(now, false);
        }
        LITTLEFS = {}; // Between the two: the note is there again, and the values are the same.
        LITTLEFS.files[primary] = file;
        LITTLEFS.files[backup] = now;
        expectConverted(file, false);
        LITTLEFS = {};
        LITTLEFS.files[primary] = LITTLEFS.files[backup] = file = now;
    }
    assert(checked == 5 && file.find("\"sensorNotes\":[0,0,0,0,0,0,0,0,0,0]") != std::string::npos);
}

#ifdef TEST_FACTORY_CONFIG
// Nothing of a new device shares a pin.
void testFactoryPins()
{
    unsigned shared = 0;
    for (const LiveGroup &in : liveGroups())
        for (unsigned row = 0; row < (in.rows ? in.rows : 1); ++row)
        {
            alignas(8) uint8_t draft[maxDraft];
            readLive(in.group, reinterpret_cast<const char *>(&config) + in.offset + row * in.rowSize, draft, row);
            for (unsigned i = 0; i < in.group.count; ++i)
                if (const PinUser other = otherPinUser(config, in, row, i, draft); other.group)
                {
                    printf("%s/%u %s: pin %g is also that of %s/%u\n", in.key, row + 1, in.group.fields[i].key,
                           numberOf(in.group.fields[i], draft), other.group, other.row + 1);
                    ++shared;
                }
        }
    assert(!shared);
}

void testFactory()
{
    memset(static_cast<void *>(&config), 0, sizeof(config));
    defaultConfig(config);
    testFactoryPins();
    const std::string file = stored(config);
    assert(!load().converted);

    // As the first save of older firmware. Every unit of it is known, and a row changes only
    // where the driver now gives something else.
    const Loaded old = loadOld(config);
    assert(old.converted);
    unsigned changed = 0;
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
    {
        const SensorInfo &before = config.sensor[row], &after = old.settings->sensor[row];
        const uint8_t note = old.settings->sensor_notes[row];
        const bool ina219 = (before.port == PORT_INA219_I2C0 || before.port == PORT_INA219_I2C1) && before.type != SENSOR_VOLTAGE;
        const bool battery = before.port == PORT_BATTERY && FACTORY_BATTERY_CHANGED;
        assert(after.type == before.type && !strcmp(after.unit, fw::sensor::unitText(fw::sensor::quantityOf(before.type).unit)));
        assert(note == (ina219 ? 6 : battery ? 1 : 0));
        const bool rate = (before.port == PORT_CNT_0 || before.port == PORT_CNT_1) && before.type != SENSOR_RAIN;
        const float factor = before.eqns[1] * (rate ? before.samplerate : 1);
        assert(after.eqns[0] == before.eqns[0] && std::fabs(after.eqns[1] / factor - 1) < 1e-6 && after.eqns[2] == before.eqns[2]);
        changed += note != 0;
    }
    printf("%u rows to look at\n", changed);
}
#endif

} // namespace

#ifndef TEST_FACTORY_CONFIG
// What the driver of this version gives for the old reading.
double newReading(const SensorInfo &row, double old)
{
    if (row.port == PORT_INA219_I2C0 || row.port == PORT_INA219_I2C1)
        return row.type == SENSOR_CURRENT || row.type == SENSOR_POWER ? old * 0.001 : old;
    if ((row.port == PORT_ADS1115_I2C0 || row.port == PORT_ADS1115_I2C1) && row.type != SENSOR_VOLTAGE)
        return old * (row.port == PORT_ADS1115_I2C0 ? 2.048 : 4.096) / 32768;
    if ((row.port == PORT_CNT_0 || row.port == PORT_CNT_1) && row.type != SENSOR_RAIN && row.samplerate)
        return old / row.samplerate;
    return old;
}

// Each input with each type, each weather field and many texts. Whatever becomes of the row,
// a telemetry channel sends the same number, and a change of the meaning has a note.
void testEveryRow()
{
    const char *const units[] = {"", " ", "mA", "A", "mW", "mV", "V", "F", "\302\260C", "%", "psi", "hPa(mBar)", "kPh", "m/s", "bananas99",
                                 "\340\270\242\340\270\220C", "\340\270\256\340\270\234g/m"};
    const Settings settings = empty();
    unsigned count = 0;
    for (unsigned port = 0; port < SENSOR_PORT_NUM; ++port)
        for (unsigned type = 0; type <= fw::sensor::quantityCount; ++type)
            for (unsigned field = 0; field <= WX_SENSOR_NUM; ++field)
                for (const char *unit : units)
                {
                    *settings = {};
                    const bool counter = port == PORT_CNT_0 || port == PORT_CNT_1;
                    setRow(*settings, 4, port, type, counter && type == SENSOR_RAIN ? 0 : 0.0001f, 0.25f, counter && type == SENSOR_RAIN ? 0 : 5, unit);
                    if (field < WX_SENSOR_NUM)
                        settings->wx_sensor_enable[field] = true, settings->wx_sensor_ch[field] = 5;
                    settings->trk_tlm_sensor[2] = 5;
                    settings->trk_tlm_factor[2] = 1;
                    settings->trk_tlm_offset[2] = 3;
                    settings->sensor[4].samplerate = 60;
                    const SensorInfo old = settings->sensor[4];
                    normalizeSettings(*settings, 0, 0);
                    const SensorInfo &row = settings->sensor[4];
                    const auto note = static_cast<SensorNote>(settings->sensor_notes[4]);
                    ++count;
                    if (type >= fw::sensor::quantityCount)
                    {
                        assert(!memcmp(&row, &old, sizeof(row)) && note == SensorNote::None);
                        continue;
                    }
                    assert(row.port == old.port && strlen(row.unit) <= unitBytes);
                    assert(row.type == old.type || (note != SensorNote::None && fw::sensor::givesRawNumber(port, row.type)));
                    assert(!strcmp(row.unit, fw::sensor::unitText(fw::sensor::quantityOf(row.type).unit)) || note != SensorNote::None);
                    // What the weather report sends for the same reading, field I in mA.
                    if (field < WX_SENSOR_NUM && note != SensorNote::NumberChanged)
                    {
                        const double raw = 1234, now = newReading(old, raw);
                        const double sent = double(old.eqns[0]) * raw * raw + double(old.eqns[1]) * raw + old.eqns[2];
                        const double value = double(row.eqns[0]) * now * now + double(row.eqns[1]) * now + row.eqns[2];
                        assert(std::fabs(value * (field == 24 ? 1000 : 1) - sent) <= 1e-5 * std::fabs(sent) || port == PORT_CCS811_I2C0 || port == PORT_CCS811_I2C1);
                        assert(port != PORT_ADC || type == SENSOR_TEMPERATURE || type == SENSOR_WATER_TEMPERATURE || type == SENSOR_RAIN || type == SENSOR_VOLTAGE ||
                               type == SENSOR_CURRENT || type == SENSOR_POWER || type == SENSOR_BAT_VOLTAGE);
                    }
                    // This driver gave a wrong number, so the row has to change.
                    if ((port == PORT_CCS811_I2C0 || port == PORT_CCS811_I2C1) && type == SENSOR_TVOC)
                        continue;
                    const double raw = 1234, now = newReading(old, raw);
                    const double before = double(old.eqns[0]) * raw * raw + double(old.eqns[1]) * raw + old.eqns[2] + 3;
                    const double value = double(row.eqns[0]) * now * now + double(row.eqns[1]) * now + row.eqns[2];
                    const double after = value * settings->trk_tlm_factor[2] + settings->trk_tlm_offset[2];
                    if (std::fabs(after - before) > 1e-5 * std::fabs(before))
                    {
                        fprintf(stderr, "port %u type %u field %u %s: %g became %g\n", port, type, field, unit, before, after);
                        abort();
                    }
                }
    assert(count == (SENSOR_PORT_NUM) * (fw::sensor::quantityCount + 1) * (WX_SENSOR_NUM + 1) * (sizeof(units) / sizeof(units[0])));
}

// The texts that a save on the old page has left, byte for byte.
void testGarbledUnits()
{
    const struct { uint16_t type; const char *text; } saved[] = {
        {SENSOR_TEMPERATURE, "\340\270\242\340\270\220C"}, {SENSOR_WIND_DIR, "\340\270\242\340\270\220"},
        {SENSOR_PM25, "\340\270\256\340\270\234g/m"}, {SENSOR_LUMINOSITY, "W/m\340\270\242\340\270\223"}};
    for (const auto &item : saved)
    {
        const Settings settings = empty();
        setRow(*settings, 0, PORT_MODBUS_16, item.type, 0, 0.1f, 0, item.text);
        const Loaded result = loadOld(*settings);
        const SensorInfo &row = result.settings->sensor[0];
        assert(result.settings->sensor_notes[0] == 0 && row.type == item.type && row.eqns[1] == 0.1f);
        assert(!strcmp(row.unit, fw::sensor::unitText(fw::sensor::quantityOf(item.type).unit)));
    }
}
#endif

int main()
{
#ifdef TEST_FACTORY_CONFIG
    testFactory();
#else
    testEveryRow();
    testGarbledUnits();
    testRepeats();
    testCoefficients();
    testPowerLoss();
    testChecked();
    puts("Units of older sensor settings passed");
#endif
}
