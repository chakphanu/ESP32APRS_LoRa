// The rules for the settings, and what they say about old settings files.
#include "config.h"
#include "LITTLEFS.h"
#include "settings/groups.h"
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
        copyFields(radioGroup, &radio, &draft);
    return result;
}

static Issue at(const Result &result, const char *key) { return result.issues[find(radioGroup, key)]; }

static void testTable()
{
    for (const Group *group : {&radioGroup, &transmitGroup, &serverGroup})
        for (unsigned i = 0; i < group->count; ++i)
        {
            assert(find(*group, group->fields[i].key) == i);
            assert(group->fields[i].offset + group->fields[i].size <= group->size);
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
            assert((issueOf(radio, "power") == Issue::None) == ((power >= 2 && power <= 17) || power == 20));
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
    copyFields(radioGroup, &live, &radio);
    assert(live.power == 17 && live.nss_gpio == 33);

    const uint32_t tag = tagOf(radioGroup, &radio, 1);
    assert(tag == tagOf(radioGroup, &radio, 1) && tag != tagOf(radioGroup, &radio, 2));
    radio.cad = !radio.cad;
    assert(tag != tagOf(radioGroup, &radio, 1));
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
            std::string file = "{" + std::string(old.file) + "}";
            if (second)
                for (size_t from = 0; (from = file.find("\"rf", from)) != std::string::npos; from += 4)
                    file.insert(from + 3, "1");
            LITTLEFS = {};
            LITTLEFS.files["/default.cfg"] = file;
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
    testChips();
    testChanges();
    testOldFiles();
    std::puts("Settings rules and old settings files passed");
}
