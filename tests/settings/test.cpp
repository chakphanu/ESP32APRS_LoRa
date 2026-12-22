// The rules for the settings, and what they say about old settings files.
#include "config.h"
#include "LITTLEFS.h"
#include "settings/groups.h"
#include "aprs/packet_type.h"
#include <ArduinoJson.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace fw::settings;
fs::LITTLEFSFS LITTLEFS;

static Value number(double value) { return {Value::Type::Number, value, nullptr}; }
static Value flag(bool value) { return {Value::Type::Flag, value ? 1.0 : 0.0, nullptr}; }
static Value text(const char *value) { return {Value::Type::Text, 0, value}; }

static Issue issueOf(const RadioConfig &radio, const char *key)
{
    const unsigned index = find(radioGroup, key);
    assert(index < radioGroup.count);
    return check(radioGroup, index, &radio);
}

static RadioConfig lora(uint8_t type)
{
    RadioConfig radio{};
    radio.en = true;
    radio.type = type;
    radio.mode = RF_MODE_LoRa;
    radio.freq = 433.775F;
    radio.bw = 125;
    radio.br = 9.6F;
    radio.sf = 12;
    radio.cr = 5;
    radio.sync = 0x12;
    radio.power = 10;
    radio.max_power = 22;
    radio.preamble = 8;
    radio.shaping = 2;
    return radio;
}

struct Result
{
    bool good;
    Issue issues[maxFields];
};

// One request of a client: the values and then the check of the whole draft.
static Result change(RadioConfig &radio, std::initializer_list<std::pair<const char *, Value>> values)
{
    const RadioConfig before = radio;
    RadioConfig draft = radio;
    Result result{};
    uint32_t changed = 0;
    for (const auto &[key, value] : values)
    {
        const unsigned index = find(radioGroup, key);
        assert(index < radioGroup.count);
        changed |= 1u << index;
        result.issues[index] = assign(radioGroup.fields[index], &draft, value);
    }
    result.good = accept(radioGroup, &before, &draft, changed, result.issues);
    if (result.good)
        writeLive(radioGroup, &radio, &draft);
    return result;
}

static Issue at(const Result &result, const char *key) { return result.issues[find(radioGroup, key)]; }

// Symbols for LoRa, bits for FSK, where the driver lengthens a short one.
static void testPreamble()
{
    const unsigned preamble = find(radioGroup, "preamble");
    RadioConfig radio = lora(RF_SX1278);
    const auto limits = [&] { return limitsOf(radioGroup, preamble, &radio); };
    assert(limits().active && limits().min == 6);
    for (const uint8_t mode : {RF_MODE_G3RUH, RF_MODE_GFSK})
        for (const uint8_t type : {RF_SX1262, RF_SX1278})
        {
            radio.type = type;
            radio.mode = mode;
            for (const int stored : {0, 5, 8, 33, 255})
            {
                radio.preamble = stored;
                assert(limits().active && check(radioGroup, preamble, &radio) == Issue::None);
            }
        }
    // Not used, so any stored value passes and stays.
    radio.preamble = 5;
    radio.mode = RF_MODE_AIS;
    assert(!limits().active && check(radioGroup, preamble, &radio) == Issue::None);
    radio.type = RF_SX1280;
    radio.mode = RF_MODE_G3RUH;
    assert(!limits().active && check(radioGroup, preamble, &radio) == Issue::None);
    radio.mode = RF_MODE_LoRa;
    assert(limits().active && limits().step == 2 && check(radioGroup, preamble, &radio) != Issue::None);
}

static void testTable()
{
    for (const Group *group : {&radioGroup, &transmitGroup, &serverGroup, &weatherGroup, &weatherSourcesGroup, &sensorGroup,
                               &igateGroup, &igateBeaconGroup, &digiGroup, &digiBeaconGroup, &trackerGroup, &trackerPositionGroup, &telemetryGroup, &telemetryNumberGroup, &telemetryBitGroup,
                               &filterGroup, &uplinkFilterGroup, &channelGroup})
    {
        assert(group->count <= maxFields && group->size <= maxDraft);
        for (unsigned i = 0; i < group->count; ++i)
        {
            const Field &field = group->fields[i];
            assert(find(*group, field.key) == i);
            assert(field.offset + field.size <= group->size);
            const bool wide = field.store == Store::F32 || field.store == Store::I32;
            assert(field.offset % (wide ? 4 : field.store == Store::U16 ? 2 : 1) == 0);
            for (unsigned n = 0; group->places && n < i; ++n)
                assert(group->fields[n].offset + group->fields[n].size <= field.offset);
        }
    }
    assert(find(radioGroup, "none") == radioGroup.count);

    RadioConfig radio = lora(RF_SX1262);
    // Nothing wraps, is cut or is stored when it is refused.
    const Field &sf = radioGroup.fields[find(radioGroup, "sf")];
    for (const Value &bad : {number(261), number(4), number(NAN), number(INFINITY)})
        assert(assign(sf, &radio, bad) == Issue::OutOfRange);
    for (const Value &bad : {number(9.5), text("9"), flag(true), Value{}})
        assert(assign(sf, &radio, bad) == Issue::WrongType);
    assert(radio.sf == 12);
    assert(assign(radioGroup.fields[find(radioGroup, "cad")], &radio, number(1)) == Issue::WrongType);

    struct Server { uint16_t port; char between[10]; char host[20]; } server{14580, "N0CALL", "a.example"};
    static_assert(offsetof(Server, host) == offsetof(Configuration, igate_host) - offsetof(Configuration, aprs_port));
    const Field &host = serverGroup.fields[find(serverGroup, "server")];
    assert(assign(host, &server, text("12345678901234567890")) == Issue::TooLong);
    assert(assign(host, &server, text("a\nb")) == Issue::BadText);
    assert(!std::strcmp(server.host, "a.example"));
    assert(assign(host, &server, text("aprs.nakhonthai.net")) == Issue::None);
    assert(!std::strcmp(server.host, "aprs.nakhonthai.net") && !std::strcmp(server.between, "N0CALL"));
    assert(assign(host, &server, Value{}) == Issue::None && !server.host[0] && !server.host[19]);
    // Spaces around a copied name are not part of it.
    for (const char *copied : {" aprs.example", "aprs.example  ", " aprs.example "})
        assert(assign(host, &server, text(copied)) == Issue::None && !std::strcmp(server.host, "aprs.example"));
    assert(assign(host, &server, text("a b")) == Issue::BadText && !std::strcmp(server.host, "aprs.example"));
    assert(assign(host, &server, text("   ")) == Issue::None && !server.host[0]);
    // A text without its end is not read beyond its array.
    std::memset(server.host, 'x', sizeof(server.host));
    size_t length;
    textOf(host, &server, length);
    assert(length == sizeof(server.host));
}

static void testChips()
{
    for (int power = -30; power <= 40; ++power)
    {
        RadioConfig radio = lora(RF_SX1278);
        radio.power = power;
        for (uint8_t type : {RF_SX1272, RF_SX1273, RF_SX1276, RF_SX1278, RF_SX1279})
        {
            radio.type = type;
            assert((issueOf(radio, "power") == Issue::None) == (power >= 2 && power <= 20 && (type <= RF_SX1273 || (power != 18 && power != 19))));
        }
        radio.type = RF_SX1262;
        assert((issueOf(radio, "power") == Issue::None) == (power >= -9 && power <= 22));
    }
    RadioConfig radio = lora(RF_SX1262);
    radio.mode = RF_MODE_G3RUH;
    radio.bw = 15.6F;
    assert(issueOf(radio, "bandwidth") == Issue::NotAnOption);
    radio.type = RF_SX1278;
    assert(issueOf(radio, "bandwidth") == Issue::None);
    // Not used in this mode, so not checked.
    radio.sf = 0;
    assert(issueOf(radio, "sf") == Issue::None);
}

static void testChanges()
{
    // The order of the values does not matter, only the result counts.
    RadioConfig radio = lora(RF_SX1262);
    assert(change(radio, {{"power", number(20)}, {"chip", number(RF_SX1278)}}).good);
    assert(radio.type == RF_SX1278 && radio.power == 20);

    // A change that makes another value invalid is refused, and it names it.
    radio = lora(RF_SX1262);
    radio.power = 19;
    const RadioConfig before = radio;
    Result result = change(radio, {{"chip", number(RF_SX1278)}});
    assert(!result.good && at(result, "power") == Issue::NotAnOption && at(result, "chip") == Issue::None);
    assert(!std::memcmp(&radio, &before, sizeof(radio)));

    // A stored value that is refused keeps its issue and its value while other
    // values change. It never becomes another power.
    radio.type = RF_SX1278;
    result = change(radio, {{"freq", number(434.0)}});
    assert(result.good && at(result, "power") == Issue::NotAnOption);
    assert(radio.power == 19 && radio.freq == 434.0F);
    // To send the same refused value again is a wish for it.
    assert(!change(radio, {{"power", number(19)}}).good);
    assert(!change(radio, {{"power", number(18)}}).good && radio.power == 19);
    assert(change(radio, {{"power", number(17)}}).good && radio.power == 17);

    // The pins are not in the group.
    RadioConfig live = lora(RF_SX1262);
    live.nss_gpio = 33;
    writeLive(radioGroup, &live, &radio);
    assert(live.power == 17 && live.nss_gpio == 33);

    const uint32_t tag = tagOf(radioGroup, &radio);
    RadioConfig other = radio;
    assert(sameValues(radioGroup, &radio, &other));
    // The settings file gives back 433.775 as the float next to it.
    other.freq = std::nextafter(radio.freq, 1000.0f);
    assert(tag == tagOf(radioGroup, &other) && !sameValues(radioGroup, &radio, &other));
    other.freq = radio.freq + 0.001f;
    assert(tag != tagOf(radioGroup, &other));
    radio.cad = !radio.cad;
    assert(tag != tagOf(radioGroup, &radio));
}

// Every field of a group, written with one value and read back.
static Issue set(const Group &group, void *live, const char *key, const Value &value, unsigned row = 0)
{
    alignas(8) unsigned char draft[maxDraft] = {}, before[maxDraft];
    readLive(group, live, draft, row);
    std::memcpy(before, draft, sizeof(before));
    const unsigned index = find(group, key);
    assert(index < group.count);
    Issue issues[maxFields] = {};
    issues[index] = assign(group.fields[index], draft, value);
    if (accept(group, before, draft, 1u << index, issues))
        writeLive(group, live, draft, row);
    return issues[index];
}

static void testWeather()
{
    static Configuration config{};
    config.wx_flage = 77;
    config.wx_interval = 600;
    std::strcpy(config.wx_mycall, "N0CALL");
    const auto station = [](const char *key, const Value &value) { return set(weatherGroup, &config.wx_en, key, value); };
    assert(station("callsign", text("e0test")) == Issue::None && !std::strcmp(config.wx_mycall, "E0TEST"));
    for (const char *bad : {"E0 TEST", "E0TEST-1", "E0TEST>", "\xc3\xa9"})
        assert(station("callsign", text(bad)) == Issue::BadText);
    assert(station("callsign", text("")) == Issue::Missing && station("callsign", Value{}) == Issue::Missing);
    assert(station("callsign", text("E0TESTTEST")) == Issue::TooLong && !std::strcmp(config.wx_mycall, "E0TEST"));
    assert(station("callsign", text("E0")) == Issue::TooShort);
    // The call sign, the dash and the SSID have nine characters at most.
    for (const Group *group : {&weatherGroup, &igateGroup, &digiGroup, &trackerGroup, &telemetryGroup})
    {
        alignas(8) uint8_t draft[maxDraft] = {};
        const unsigned call = find(*group, "callsign"), ssid = find(*group, "ssid");
        for (const auto &[name, longest] : {std::pair<const char *, float>{"E0A", 15}, {"E0TEST", 15}, {"E0TESTA", 9}, {"E0TESTAB", 0}, {"E0TESTABC", 0}})
        {
            assert(assign(group->fields[call], draft, text(name)) == Issue::None && limitsOf(*group, ssid, draft).max == longest);
            assert(assign(group->fields[ssid], draft, number(longest)) == Issue::None && check(*group, ssid, draft) == Issue::None);
            assert(assign(group->fields[ssid], draft, number(longest + 1)) != Issue::None || check(*group, ssid, draft) == Issue::OutOfRange);
        }
    }
    assert(station("comment", text("Rain or shine")) == Issue::None && station("object", text("Wx-1")) == Issue::None);
    assert(!std::strcmp(config.wx_comment, "Rain or shine") && !std::strcmp(config.wx_object, "Wx-1"));
    assert(station("interval", number(0)) == Issue::OutOfRange && station("interval", number(60)) == Issue::None);
    assert(station("path", number(17)) == Issue::OutOfRange && station("ssid", number(16)) == Issue::OutOfRange);
    assert(station("latitude", number(-90.1)) == Issue::OutOfRange && station("latitude", number(13.75631)) == Issue::None);
    assert(station("longitude", number(100.50177)) == Issue::None && station("altitude", number(12.5)) == Issue::None);
    assert(station("enable", flag(true)) == Issue::None && station("via_rf2", flag(true)) == Issue::None);
    assert(config.wx_en && config.wx_2rf2 && !config.wx_2rf && !config.wx_2inet && config.wx_interval == 60);
    assert(config.wx_lat == 13.75631F && config.wx_lon == 100.50177F && config.wx_alt == 12.5F && config.wx_flage == 77);
    // The fixed position does not count while the receiver gives it.
    config.wx_lat = 500;
    const unsigned latitude = find(weatherGroup, "latitude");
    assert(check(weatherGroup, latitude, &config.wx_en) == Issue::OutOfRange);
    config.wx_gps = true;
    assert(check(weatherGroup, latitude, &config.wx_en) == Issue::None);
    assert(limitsOf(weatherGroup, find(weatherGroup, "use_gnss"), &config.wx_en).active);
}

static void testSources()
{
    static Configuration config{};
    const auto source = [](const char *key, double value) { return set(weatherSourcesGroup, &config, key, number(value)); };
    // Turned off, but it remembers its sensor. Nobody touches it here.
    config.wx_sensor_ch[7] = 4;
    config.wx_sensor_avg[7] = true;
    const auto is = [](unsigned i, bool enable, unsigned channel, bool average) {
        return config.wx_sensor_enable[i] == enable && config.wx_sensor_ch[i] == channel && config.wx_sensor_avg[i] == average;
    };
    assert(source("temperature", 3) == Issue::None && is(3, true, 3, false));
    assert(source("solar_volt", 1010) == Issue::None && is(25, true, 10, true));
    assert(source("temperature", 0) == Issue::None && is(3, false, 3, false));
    for (const double bad : {11.0, 1000.0, 1011.0, 2001.0})
        assert(source("rain", bad) == Issue::NotAnOption && is(4, false, 0, false));
    assert(is(7, false, 4, true));
    // What an old file may hold is shown as it is and stays.
    config.wx_sensor_enable[8] = config.wx_sensor_avg[8] = true;
    config.wx_sensor_ch[8] = 255;
    config.wx_sensor_enable[9] = true;
    uint16_t draft[26];
    readLive(weatherSourcesGroup, &config, draft);
    assert(draft[8] == 1255 && draft[9] == 0 && check(weatherSourcesGroup, 8, draft) == Issue::NotAnOption);
    assert(source("snow", 2) == Issue::None && is(8, true, 255, true) && is(9, true, 0, false));
}

static void testSensor()
{
    SensorInfo sensor{};
    const auto put = [&](const char *key, const Value &value) { return set(sensorGroup, &sensor, key, value); };
    assert(put("type", number(32)) == Issue::OutOfRange && put("input", number(PORT_ADC)) == Issue::None);
    assert(put("type", number(32)) == Issue::None && put("type", number(33)) == Issue::OutOfRange);
    assert(put("unit", text("psi")) == Issue::None && put("input", number(34)) == Issue::None && sensor.port == PORT_ADC);
    assert(put("type", number(31)) == Issue::None && put("input", number(34)) == Issue::None && put("input", number(35)) == Issue::OutOfRange);
    assert(put("unit", text("\xc2\xb5g/m\xc2\xb3")) == Issue::None && put("unit", text("12345678")) == Issue::TooLong);
    assert(put("name", text("SoilMoisture")) == Issue::None && put("address", number(65535)) == Issue::None);
    assert(put("factor_a", number(1)) == Issue::None && put("factor_b", number(-2.5)) == Issue::None);
    assert(put("factor_c", number(1e7)) == Issue::OutOfRange && put("factor_c", number(3)) == Issue::None);
    assert(put("sample_time", number(5)) == Issue::None && put("average_time", number(600)) == Issue::None);
    assert(put("enable", flag(true)) == Issue::None && sensor.enable && sensor.type == 31 && sensor.port == 34);
    // Only the address of an I2C device is known in hexadecimal: not a pin, a
    // register or the channel of a converter.
    const unsigned address = find(sensorGroup, "address");
    unsigned hexInputs = 0;
    for (sensor.port = 0; sensor.port < SENSOR_PORT_NUM; ++sensor.port)
        if (limitsOf(sensorGroup, address, &sensor).hex)
            ++hexInputs, assert((sensor.port >= PORT_BME280_I2C0 && sensor.port <= PORT_BMP280_I2C1) ||
                                sensor.port == PORT_CCS811_I2C0 || sensor.port == PORT_CCS811_I2C1);
    assert(hexInputs == 6 && !limitsOf(sensorGroup, find(sensorGroup, "input"), &sensor).hex);
    assert(sensor.address == 65535 && sensor.samplerate == 5 && sensor.averagerate == 600);
    assert(sensor.eqns[0] == 1 && sensor.eqns[1] == -2.5F && sensor.eqns[2] == 3);
    assert(!std::strcmp(sensor.unit, "\xc2\xb5g/m\xc2\xb3") && !std::strcmp(sensor.parm, "SoilMoisture"));
}

// Every byte of a packed group comes from its own setting and goes back there.
static void testPlaces()
{
    static Configuration from, to;
    for (unsigned i = 0; i < sizeof(from); ++i)
        reinterpret_cast<uint8_t *>(&from)[i] = i * 7 + i / 256;
    for (const Group *group : {&igateGroup, &igateBeaconGroup, &digiGroup, &digiBeaconGroup, &trackerGroup, &trackerPositionGroup, &telemetryGroup})
    {
        alignas(8) uint8_t draft[maxDraft] = {}, again[maxDraft] = {};
        std::memset(static_cast<void *>(&to), 0, sizeof(to));
        readLive(*group, &from, draft);
        writeLive(*group, &to, draft);
        readLive(*group, &to, again);
        assert(!std::memcmp(draft, again, group->size));
        unsigned copied = 0, wanted = 0;
        for (unsigned i = 0; i < sizeof(to); ++i)
            if (const uint8_t byte = reinterpret_cast<uint8_t *>(&to)[i])
                ++copied, assert(byte == reinterpret_cast<uint8_t *>(&from)[i]);
        for (unsigned i = 0; i < group->count; ++i)
            for (unsigned n = 0; n < group->fields[i].size; ++n)
                wanted += draft[group->fields[i].offset + n] != 0;
        assert(copied == wanted);
    }

    Configuration config{};
    alignas(8) uint8_t draft[maxDraft] = {};
    std::strcpy(config.igate_mycall, "N0CALL");
    assert(set(igateGroup, &config, "callsign", text("e0abc")) == Issue::None && set(igateGroup, &config, "rf_to_inet", flag(true)) == Issue::None);
    assert(set(igateGroup, &config, "server_filter", text("m/10")) == Issue::None);
    assert(!std::strcmp(config.igate_mycall, "E0ABC") && config.rf2inet && !config.inet2rf && !std::strcmp(config.igate_filter, "m/10"));

    const auto put = [&](const char *key, const Value &value) { return set(igateBeaconGroup, &config, key, value); };
    for (const char *good : {"L&", "/>", "\\>", "9#", "/~"})
        assert(put("symbol", text(good)) == Issue::None);
    for (const char *bad : {"/", "l&", "/ ", "->", "/\x7f"})
        assert(put("symbol", text(bad)) == Issue::BadText);
    assert(put("symbol", text("")) == Issue::Missing && put("symbol", text("/>>")) == Issue::TooLong);
    // No station can lose its symbol, also not the ones of the SmartBeacon.
    for (const auto &[group, key] : {std::pair<const Group *, const char *>{&igateBeaconGroup, "symbol"}, {&digiBeaconGroup, "symbol"},
                                     {&trackerPositionGroup, "symbol"}, {&trackerPositionGroup, "symbol_moving"}, {&trackerPositionGroup, "symbol_standing"}})
        assert(set(*group, &config, key, text("")) == Issue::Missing && set(*group, &config, key, text("/")) == Issue::BadText);
    assert(put("interval", number(9)) == Issue::OutOfRange && put("telemetry_every", number(256)) == Issue::OutOfRange);
    assert(put("status", text("on air")) == Issue::None && put("latitude", number(-13.5)) == Issue::None && put("via_rf2", flag(true)) == Issue::None);
    const auto active = [&](const char *key) { readLive(igateBeaconGroup, &config, draft); return limitsOf(igateBeaconGroup, find(igateBeaconGroup, key), draft).active; };
    assert(active("latitude") && active("altitude") && put("use_gnss", flag(true)) == Issue::None);
    assert(!active("latitude") && !active("longitude") && !active("altitude") && active("use_gnss") && active("via_rf"));
    assert(!std::strcmp(config.igate_status, "on air") && !config.igate_comment[0] && config.igate_lat == -13.5F);
    assert(!std::strcmp(config.igate_symbol, "/~") && config.igate_loc2rf2 && config.igate_gps && !config.digi_loc2rf2);
}

// The fields that a tracker uses depend on where the position comes from.
static void testTracker()
{
    static Configuration config;
    const auto put = [&](const char *key, const Value &value) { return set(trackerPositionGroup, &config, key, value); };
    const auto used = [&] {
        alignas(8) uint8_t draft[maxDraft] = {};
        readLive(trackerPositionGroup, &config, draft);
        std::string keys;
        for (unsigned i = 0; i < trackerPositionGroup.count; ++i)
            if (limitsOf(trackerPositionGroup, i, draft).active)
                keys += trackerPositionGroup.fields[i].key + std::string(" ");
        return keys;
    };
    config.trk_gps = false;
    config.trk_smartbeacon = true;
    assert(used() == "use_gnss latitude longitude altitude interval symbol ");
    assert(put("use_gnss", flag(true)) == Issue::None);
    assert(used() == "use_gnss smart symbol_moving symbol_standing slow_speed fast_speed standing_interval moving_interval "
                     "turn_interval turn_angle ");
    config.trk_hspeed = 120;
    assert(put("slow_speed", number(100)) == Issue::None && put("fast_speed", number(100)) == Issue::OutOfRange);
    assert(put("fast_speed", number(101)) == Issue::None && config.trk_hspeed == 101 && config.trk_lspeed == 100);
    // These do not fit their byte, or never happen.
    assert(put("turn_angle", number(181)) == Issue::OutOfRange && put("moving_interval", number(256)) == Issue::OutOfRange);
    assert(put("smart", flag(false)) == Issue::None && used() == "use_gnss smart interval symbol ");
    assert(put("interval", number(4)) == Issue::OutOfRange && put("interval", number(5)) == Issue::None);

    alignas(8) uint8_t draft[maxDraft] = {};
    const auto mice = [&] { return readLive(trackerGroup, &config, draft), limitsOf(trackerGroup, find(trackerGroup, "mice_type"), draft).active; };
    config.trk_compress = false;
    assert(!mice() && set(trackerGroup, &config, "compress", flag(true)) == Issue::None && mice());
    assert(set(trackerGroup, &config, "mice_type", number(9)) == Issue::OutOfRange);
}

// The numbers and the bits share the arrays, and all bits share one byte.
static void testTelemetry()
{
    static Configuration config;
    config.tlm0_BITS_Active = 0x81;
    for (unsigned row = 0; row < telemetryNumbers; ++row)
    {
        const auto put = [&](const char *key, const Value &value) { return set(telemetryNumberGroup, &config, key, value, row); };
        assert(put("counter", number(10 - row)) == Issue::None && put("counter", number(11)) == Issue::OutOfRange);
        assert(put("name", text(("N" + std::to_string(row)).c_str())) == Issue::None && put("factor_b", number(row + .1)) == Issue::None);
    }
    for (unsigned row = 0; row < telemetryBits; ++row)
    {
        const auto put = [&](const char *key, const Value &value) { return set(telemetryBitGroup, &config, key, value, row); };
        const uint8_t before = config.tlm0_BITS_Active;
        assert(put("state", number(8 - row)) == Issue::None && put("state", number(9)) == Issue::OutOfRange);
        assert(put("unit", text(("U" + std::to_string(row)).c_str())) == Issue::None && config.tlm0_BITS_Active == before);
        assert(put("active_high", flag(true)) == Issue::None && config.tlm0_BITS_Active == (before | 1u << row));
        assert(put("active_high", flag(false)) == Issue::None && config.tlm0_BITS_Active == (before & ~(1u << row)));
        assert(put("active_high", flag(before >> row & 1)) == Issue::None && config.tlm0_BITS_Active == before);
    }
    for (unsigned i = 0; i < 13; ++i)
    {
        assert(config.tml0_data_channel[i] == (i < 5 ? 10 - i : 13 - i));
        assert(config.tlm0_PARM[i] == (i < 5 ? "N" + std::to_string(i) : "") && config.tlm0_UNIT[i] == (i < 5 ? "" : "U" + std::to_string(i - 5)));
    }
    assert(config.tlm0_EQNS[4][1] == 4.1F && !config.tlm0_EQNS[4][0] && !config.tlm0_EQNS[4][2]);
}

static void testFilters()
{
    uint16_t live = FILTER_MESSAGE | FILTER_MICE | FILTER_THIRDPARTY | FILTER_ENABLE_ALL;
    alignas(8) uint8_t draft[maxDraft] = {};
    readLive(uplinkFilterGroup, &live, draft);
    assert(numberOf(uplinkFilterGroup.fields[find(uplinkFilterGroup, "pass_all")], draft) == 1);
    assert(!limitsOf(uplinkFilterGroup, 0, draft).active && limitsOf(uplinkFilterGroup, uplinkFilterGroup.count - 1, draft).active);
    assert(set(uplinkFilterGroup, &live, "pass_all", flag(false)) == Issue::None && live == (FILTER_MESSAGE | FILTER_MICE | FILTER_THIRDPARTY));
    assert(set(uplinkFilterGroup, &live, "pass_mice", flag(false)) == Issue::None && live == (FILTER_MESSAGE | FILTER_THIRDPARTY));
    assert(set(uplinkFilterGroup, &live, "pass_thirdparty", flag(false)) == Issue::None && live == FILTER_MESSAGE);
    readLive(uplinkFilterGroup, &live, draft);
    assert(limitsOf(uplinkFilterGroup, 0, draft).active);
    assert(set(uplinkFilterGroup, &live, "pass_weather", flag(true)) == Issue::None);
    assert(live == (FILTER_MESSAGE | FILTER_WX));
    // The other way has no switch for all packets. A bit without a field stays.
    assert(find(filterGroup, "pass_all") == filterGroup.count);
    live = FILTER_ENABLE_ALL | FILTER_BUOY | FILTER_POSITION | 1 << 12;
    assert(set(filterGroup, &live, "pass_buoy", flag(false)) == Issue::None);
    assert(live == (FILTER_ENABLE_ALL | FILTER_POSITION | 1 << 12));
}

// Each row of a channel table has its own values, for each of the stations.
static void testChannels()
{
    static Configuration config;
    const auto run = [](void *live, uint8_t (&sensor)[5], uint8_t (&precision)[5], float (&factor)[5], float (&offset)[5], char (&name)[5][10],
                        char (&unit)[5][8], float (&factors)[5][3], bool (&average)[5]) {
        for (unsigned row = 0; row < channelCount; ++row)
        {
            average[row] = true;
            const auto put = [&](const char *key, const Value &value) { assert(set(channelGroup, live, key, value, row) == Issue::None); };
            const std::string words = "Name" + std::to_string(row);
            put("sensor", number(row + 1)), put("name", text(words.c_str())), put("unit", text("mA")), put("precision", number(row));
            put("factor", number(row * 1000)), put("offset", number(row + .5)), put("factor_a", number(row)), put("factor_b", number(-1. * row)), put("factor_c", number(100));
            assert(set(channelGroup, live, "sensor", number(11), row) == Issue::OutOfRange);
            assert(limitsOf(channelGroup, 0, live).options.count == 11);
        }
        for (unsigned row = 0; row < channelCount; ++row)
        {
            assert(sensor[row] == row + 1 && precision[row] == row && factor[row] == row * 1000.F && offset[row] == row + .5F && average[row]);
            assert(name[row] == "Name" + std::to_string(row) && !std::strcmp(unit[row], "mA"));
            assert(factors[row][0] == row && factors[row][1] == -1.F * row && factors[row][2] == 100);
        }
    };
#define RUN(station) run(config.station##_tlm_avg, config.station##_tlm_sensor, config.station##_tlm_precision, \
                         config.station##_tlm_factor, config.station##_tlm_offset, config.station##_tlm_PARM, config.station##_tlm_UNIT, \
                         config.station##_tlm_EQNS, config.station##_tlm_avg)
    RUN(igate);
    assert(!config.digi_tlm_sensor[0] && !config.trk_tlm_sensor[4]);
    RUN(digi);
    RUN(trk);
#undef RUN
}

// Values that the old page or an AT command could store.
static void testOldFiles()
{
    struct Case
    {
        const char *file;
        const char *refused; // the keys with an issue, in the order of the page
    };
    const Case cases[] = {
        {R"("rfType":9,"rfMode":1,"rfFreq":433.775,"rfBW":125,"rfSF":12,"rfCR":5,"rfPwr":19,"rfMaxPwr":22,"rfPream":8)", "power "},
        {R"("rfType":9,"rfMode":1,"rfFreq":144.41,"rfBW":10.4,"rfSF":5,"rfCR":5,"rfPwr":18,"rfMaxPwr":22,"rfPream":8)", "power sf "},
        {R"("rfType":9,"rfMode":1,"rfFreq":868,"rfBW":125,"rfSF":12,"rfCR":5,"rfPwr":22,"rfMaxPwr":22,"rfPream":8)", "freq power "},
        {R"("rfType":4,"rfMode":2,"rfFreq":433.275,"rfBW":15.6,"rfBR":9.7,"rfShaping":2,"rfPwr":22,"rfMaxPwr":22,"rfPream":8)", "bandwidth "},
        {R"("rfType":4,"rfMode":4,"rfFreq":433.275,"rfBW":232.3,"rfBR":467,"rfShaping":2,"rfPwr":-9,"rfMaxPwr":22,"rfPream":8)", "bandwidth bitrate "},
        {R"("rfType":6,"rfMode":1,"rfFreq":868,"rfBW":62.5,"rfSF":9,"rfCR":5,"rfPwr":-9,"rfMaxPwr":22,"rfPream":8)", "power bandwidth "},
        {R"("rfType":4,"rfMode":1,"rfFreq":433.775,"rfBW":125,"rfSF":12,"rfCR":5,"rfPwr":22,"rfPA":10,"rfMaxPwr":8,"rfPream":8)", ""}, // raised by the load
        {R"("rfType":0,"rfMode":0,"rfFreq":433.775,"rfBW":125,"rfBR":9.7,"rfPwr":10,"rfMaxPwr":22,"rfPream":8)", "chip mode bandwidth "},
        // Fine as they are: every bandwidth as the old page wrote it.
        {R"("rfType":9,"rfMode":1,"rfFreq":144.41,"rfBW":10.39999962,"rfSF":8,"rfCR":5,"rfPwr":20,"rfMaxPwr":22,"rfPream":8)", ""},
        {R"("rfType":4,"rfMode":1,"rfFreq":433.775,"rfBW":31.25,"rfSF":12,"rfCR":5,"rfPwr":22,"rfMaxPwr":22,"rfPream":8)", ""},
        {R"("rfType":4,"rfMode":3,"rfFreq":161.975,"rfBW":14.6,"rfBR":9.7,"rfShaping":2,"rfPwr":10,"rfMaxPwr":22,"rfPream":8)", ""},
    };
    for (const Case &old : cases)
        for (const bool second : {false, true})
        {
            std::string file = "{" + std::string(old.file) + "}"; // and the keys of every settings file
            if (second)
                for (size_t from = 0; (from = file.find("\"rf", from)) != std::string::npos; from += 4)
                    file.insert(from + 3, "1");
            LITTLEFS = {};
            LITTLEFS.files["/default.cfg"] = "{\"WiFiMode\":0,\"rfMode\":0,\"igateMycall\":\"NOCALL\"," + file.substr(1);
            Configuration config{};
            assert(loadConfiguration("/default.cfg", config));
            RadioConfig &radio = second ? config.rf1 : config.rf;

            std::string refused;
            for (unsigned i = 0; i < radioGroup.count; ++i)
                if (check(radioGroup, i, &radio) != Issue::None)
                    refused += radioGroup.fields[i].key + std::string(" ");
            if (refused != old.refused)
                std::fprintf(stderr, "%s: %s\n", file.c_str(), refused.c_str());
            assert(refused == old.refused);

            // Saving another setting writes a file that differs only in it.
            assert(saveConfiguration("/default.cfg", config));
            JsonDocument first, then;
            assert(!deserializeJson(first, LITTLEFS.files.at("/default.cfg")));
            assert(change(radio, {{"lna_gain", number(7)}}).good);
            assert(saveConfiguration("/default.cfg", config));
            assert(!deserializeJson(then, LITTLEFS.files.at("/default.cfg")));
            first[second ? "rf1LNAExt" : "rfLNAExt"] = 7;
            assert(first == then);
        }
}

int main()
{
    testTable();
    testPreamble();
    testChips();
    testChanges();
    testWeather();
    testSources();
    testSensor();
    testPlaces();
    testTracker();
    testTelemetry();
    testFilters();
    testChannels();
    testOldFiles();
    std::puts("Settings rules and old settings files passed");
}
