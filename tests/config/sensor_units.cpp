// Files of older firmware, in which rows of current and power can be in mA and mW.
#include "config.h"
#include "LITTLEFS.h"
#include "weather/data.h"
#include <ArduinoJson.h>
#include <cfloat>
#include <cmath>
#include <limits>
#include <memory>
#include <string>

fs::LITTLEFSFS LITTLEFS;

#ifdef TEST_FACTORY_CONFIG
#include <ctime>
Configuration config;
time_t systemUptime = 0;
#ifdef BUOY
unsigned long timeLEDoff = 0, timeLEDon = 0;
#endif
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
    LITTLEFS = {};
    assert(saveConfiguration(primary, settings));
    return LITTLEFS.files.at(primary);
}

// The same settings as an older version has written them, or a newer one.
std::string withKey(std::string file, int number)
{
    const std::string key = "\"sensorUnits\":1,";
    const size_t at = file.find(key);
    assert(at != std::string::npos);
    return file.replace(at, key.size(), number ? "\"sensorUnits\":" + std::to_string(number) + "," : "");
}

std::string oldFile(const Configuration &settings)
{
    return withKey(stored(settings), 0);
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

bool near(double a, double b)
{
    return std::fabs(a - b) <= 1e-5 * std::max({1.0, std::fabs(a), std::fabs(b)});
}

bool sameRow(const SensorInfo &row, const SensorInfo &wanted)
{
    for (unsigned i = 0; i < 3; ++i)
        if (!near(row.eqns[i], wanted.eqns[i]))
            return false;
    return row.enable == wanted.enable && row.port == wanted.port && row.type == wanted.type && !strcmp(row.unit, wanted.unit);
}

double number(const SensorInfo &row, double raw)
{
    return row.eqns[0] * raw * raw + row.eqns[1] * raw + row.eqns[2];
}

// What a telemetry channel sends, before the limits.
double sent(double value, uint8_t precision, float offset)
{
    return (value + offset) * std::pow(10.0, precision);
}

enum Telemetry { Same, ThreeMore, Lost };

struct Case
{
    const char *name;
    uint8_t port;
    uint16_t type;
    float a, b, c;
    const char *unit;
    float newA, newB, newC;
    const char *newUnit;
    double oldRaw, newRaw; // What the driver of each version reads.
    Telemetry telemetry;
};

const Case cases[] = {
    {"1 current", PORT_INA219_I2C0, SENSOR_CURRENT, 0, 0.001f, 0.02f, "A", 0, 1, 0.02f, "A", 150, 0.150, Same},
    {"1 current, wrong label", PORT_INA219_I2C1, SENSOR_CURRENT, 0, 0.001f, 0, "mA", 0, 1, 0, "A", 150, 0.150, Same},
    {"1 power", PORT_INA219_I2C0, SENSOR_POWER, 0, 0.001f, 0, "mW", 0, 1, 0, "W", 1806, 1.806, Same},
    {"2 current", PORT_INA219_I2C0, SENSOR_CURRENT, 0, 1, 5, "mA", 0, 1, 0.005f, "A", 150, 0.150, ThreeMore},
    {"2 current, own factor", PORT_INA219_I2C0, SENSOR_CURRENT, 0, 1.02f, 5, "mA", 0, 1.02f, 0.005f, "A", 150, 0.150, ThreeMore},
    {"2 power", PORT_INA219_I2C1, SENSOR_POWER, 0, 1, 0, "mW", 0, 1, 0, "W", 1806, 1.806, ThreeMore},
    {"3 PZEM", PORT_PZEM, SENSOR_CURRENT, 0, 1000, 20, "mA", 0, 1, 0.02f, "A", 1.5, 1.5, ThreeMore},
    {"5 factory row", PORT_INA219_I2C0, SENSOR_CURRENT, 0, 1, 0, "A", 0, 1, 0, "A", 150, 0.150, ThreeMore},
    // Not clear, so they stay as they are.
    {"INA219 with a square", PORT_INA219_I2C0, SENSOR_CURRENT, 0.1f, 1, 0, "mA", 0.1f, 1, 0, "mA", 150, 0.150, Lost},
    {"INA219 with a constant", PORT_INA219_I2C0, SENSOR_CURRENT, 0, 1, 5, "A", 0, 1, 5, "A", 150, 0.150, Lost},
    {"INA219 voltage", PORT_INA219_I2C0, SENSOR_VOLTAGE, 0, 0.001f, 0, "mA", 0, 0.001f, 0, "mA", 12, 12, Same},
    {"PZEM as delivered", PORT_PZEM, SENSOR_CURRENT, 0, 1, 0, "A", 0, 1, 0, "A", 1.5, 1.5, Same},
    {"PZEM power", PORT_PZEM, SENSOR_POWER, 0, 1000, 0, "mW", 0, 1000, 0, "mW", 1.5, 1.5, Same},
    {"analog, not in the weather", PORT_ADC, SENSOR_CURRENT, 0, 2, 0, "mA", 0, 2, 0, "mA", 100, 100, Same},
    {"other sensor", PORT_BME280_I2C0, SENSOR_TEMPERATURE, 0, 0.001f, 0, "mA", 0, 0.001f, 0, "mA", 25, 25, Same},
};

struct Role
{
    const char *name;
    uint8_t (Configuration::*sensor)[5];
    uint8_t (Configuration::*precision)[5];
    float (Configuration::*offset)[5];
    char (Configuration::*unit)[5][8];
    float (Configuration::*eqns)[5][3];
};
const Role roles[] = {
    {"tracker", &Configuration::trk_tlm_sensor, &Configuration::trk_tlm_precision, &Configuration::trk_tlm_offset,
     &Configuration::trk_tlm_UNIT, &Configuration::trk_tlm_EQNS},
    {"digipeater", &Configuration::digi_tlm_sensor, &Configuration::digi_tlm_precision, &Configuration::digi_tlm_offset,
     &Configuration::digi_tlm_UNIT, &Configuration::digi_tlm_EQNS},
    {"IGate", &Configuration::igate_tlm_sensor, &Configuration::igate_tlm_precision, &Configuration::igate_tlm_offset,
     &Configuration::igate_tlm_UNIT, &Configuration::igate_tlm_EQNS},
};

// Channel i has precision i, channel 4 belongs to another row.
void setChannels(Configuration &settings, unsigned row)
{
    for (const Role &role : roles)
        for (unsigned i = 0; i < 5; ++i)
        {
            (settings.*role.sensor)[i] = i == 4 ? row + 2 : row + 1;
            (settings.*role.precision)[i] = i;
            (settings.*role.offset)[i] = 2.5f * i;
            strcpy((settings.*role.unit)[i], "mA");
            (settings.*role.eqns)[i][1] = 0.5f;
        }
}

void checkChannels(const char *name, const Configuration &before, const Configuration &after, unsigned row,
                   double oldRaw, double newRaw, Telemetry telemetry)
{
    const double oldNumber = number(before.sensor[row], oldRaw), newNumber = number(after.sensor[row], newRaw);
    for (const Role &role : roles)
        for (unsigned i = 0; i < 5; ++i)
        {
            const bool moved = telemetry == ThreeMore && i <= 2;
            const uint8_t precision = (after.*role.precision)[i];
            const float offset = (after.*role.offset)[i];
            if ((after.*role.sensor)[i] != (before.*role.sensor)[i] || precision != i + (moved ? 3 : 0) ||
                !near(offset, 2.5 * i / (moved ? 1000 : 1)) || precision > 5 ||
                strcmp((after.*role.unit)[i], "mA") || (after.*role.eqns)[i][1] != 0.5f ||
                (i < 4 && (moved || telemetry == Same) &&
                 !near(sent(newNumber, precision, offset), sent(oldNumber, i, 2.5f * i))))
            {
                fprintf(stderr, "%s, %s, channel %u\n", name, role.name, i);
                abort();
            }
        }
}

void testRows()
{
    for (const Case &item : cases)
        for (const unsigned row : {0u, unsigned(SENSOR_NUMBER) - 2})
        {
            Settings before = empty();
            setRow(*before, row, item.port, item.type, item.a, item.b, item.c, item.unit);
            Settings wanted = empty();
            setRow(*wanted, row, item.port, item.type, item.newA, item.newB, item.newC, item.newUnit);
            const bool rowChanges = !sameRow(before->sensor[row], wanted->sensor[row]);

            const Loaded alone = loadOld(*before);
            if (!sameRow(alone.settings->sensor[row], wanted->sensor[row]) || alone.converted != rowChanges)
            {
                fprintf(stderr, "Case %s\n", item.name);
                abort();
            }
            setChannels(*before, row);
            const Loaded sending = loadOld(*before);
            assert(sameRow(sending.settings->sensor[row], wanted->sensor[row]));
            assert(sending.converted == (rowChanges || item.telemetry == ThreeMore));
            checkChannels(item.name, *before, *sending.settings, row, item.oldRaw, item.newRaw, item.telemetry);
        }
}

// The report multiplies the row of field I by 1000 now.
void testWeatherCurrent()
{
    for (const uint8_t port : {PORT_ADC, PORT_ADS1115_I2C0, PORT_ADS1115_I2C1, PORT_MCP342x_I2C0, PORT_MODBUS_16, PORT_MODBUS_32})
        for (const bool bound : {true, false})
            for (const bool milli : {true, false})
            {
                Settings before = empty();
                setRow(*before, 3, port, SENSOR_CURRENT, 0.5f, 2, 40, milli ? "mA" : "A");
                before->wx_sensor_enable[24] = bound;
                before->wx_sensor_ch[24] = 4;
                before->wx_sensor_enable[23] = true; // Another field does not count.
                before->wx_sensor_ch[23] = 4;
                setChannels(*before, 3);
                const Loaded after = loadOld(*before);
                const SensorInfo &row = after.settings->sensor[3];
                assert(after.converted == (bound && milli));
                assert(!strcmp(row.unit, bound || !milli ? "A" : "mA"));
                assert(near(number(row, 30) * (after.converted ? 1000 : 1), number(before->sensor[3], 30)));
                checkChannels("4", *before, *after.settings, 3, 30, 30, after.converted ? ThreeMore : Same);
            }
}

// Two rows of current and one of voltage read the same chip. Each has its own rule.
void testRowsOfOneSensor()
{
    Settings before = empty();
    setRow(*before, 0, PORT_INA219_I2C0, SENSOR_CURRENT, 0, 1, 0, "mA");
    setRow(*before, 1, PORT_INA219_I2C0, SENSOR_CURRENT, 0, 0.001f, 0, "A");
    setRow(*before, 2, PORT_INA219_I2C0, SENSOR_VOLTAGE, 0, 1, 0, "V");
    before->trk_tlm_sensor[0] = 1;
    before->trk_tlm_sensor[1] = 2;
    before->trk_tlm_sensor[2] = 3;
    before->trk_tlm_sensor[3] = 1; // The same row twice.
    before->trk_tlm_sensor[4] = SENSOR_NUMBER + 1;
    before->trk_tlm_precision[1] = before->trk_tlm_precision[3] = 2;
    const Loaded after = loadOld(*before);
    assert(after.converted);
    const SensorInfo *rows = after.settings->sensor;
    assert(rows[0].eqns[1] == 1 && rows[1].eqns[1] == 1 && rows[2].eqns[1] == 1);
    assert(!strcmp(rows[0].unit, "A") && !strcmp(rows[1].unit, "A") && !strcmp(rows[2].unit, "V"));
    const uint8_t precision[] = {3, 2, 0, 5, 0};
    assert(!memcmp(after.settings->trk_tlm_precision, precision, sizeof(precision)));
}

Settings mixed()
{
    Settings settings = empty();
    unsigned row = 0;
    for (const Case &item : cases)
        if (row < SENSOR_NUMBER)
            setRow(*settings, row++, item.port, item.type, item.a, item.b, item.c, item.unit);
    setChannels(*settings, 3);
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
    assert(wanted.find("\"sensorUnits\":1") != std::string::npos);

    // Loading twice, also into the settings of the first time, as a reload does.
    LITTLEFS = {};
    LITTLEFS.files[primary] = old;
    assert(loadConfiguration(primary, *loaded.settings).converted);
    assert(stored(*loaded.settings) == wanted);

    // The new file does not change any more, and neither does one from a later version.
    for (const int number : {1, 2, 99})
    {
        for (const std::string &file : {old, wanted})
        {
            const std::string current = file == old ? stored(*mixed()) : file;
            LITTLEFS = {};
            LITTLEFS.files[primary] = withKey(current, number);
            const Loaded later = load();
            assert(!later.converted);
            assert(later.settings->sensor[3].eqns[2] == (file == old ? 5 : 0.005f));
        }
    }

    // Older firmware drops the key. Its settings are converted already and must stay.
    LITTLEFS = {};
    LITTLEFS.files[primary] = withKey(wanted, 0);
    assert(stored(*load().settings) == wanted);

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

#ifdef TEST_FACTORY_CONFIG
void testFactory()
{
    memset(static_cast<void *>(&config), 0, sizeof(config));
    defaultConfig(config);
    const std::string file = stored(config);
    assert(!load().converted);
    LITTLEFS.files[primary] = withKey(file, 0);
    LITTLEFS.files.erase(backup);
    const Loaded old = load();
    assert(!old.converted && stored(*old.settings) == file);

    // An owner sends every row, with the settings of the board otherwise.
    unsigned converted = 0;
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
    {
        Settings used(new Configuration(config));
        used->igate_tlm_sensor[2] = row + 1;
        used->igate_tlm_precision[2] = 1;
        const SensorInfo &info = config.sensor[row];
        const bool milli = (info.port == PORT_INA219_I2C0 || info.port == PORT_INA219_I2C1) &&
                           (info.type == SENSOR_CURRENT || info.type == SENSOR_POWER);
        const Loaded after = loadOld(*used);
        assert(after.converted == milli && sameRow(after.settings->sensor[row], info));
        assert(after.settings->igate_tlm_precision[2] == (milli ? 4 : 1));
        converted += milli;
    }
    printf("%u rows in mA\n", converted);
}
#endif

} // namespace

int main()
{
#ifdef TEST_FACTORY_CONFIG
    testFactory();
#else
    testRows();
    testWeatherCurrent();
    testRowsOfOneSensor();
    testRepeats();
    testCoefficients();
    testPowerLoss();
    puts("Units of older sensor settings passed");
#endif
}
