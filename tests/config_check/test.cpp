// Prints what checkSettings() finds in the factory settings and in the given files.
#include "config.h"
#include "LITTLEFS.h"
#include "config/groups.h"
#include "settings/pins.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <new>
#include <sstream>
#include <string>

fs::LITTLEFSFS LITTLEFS;
Configuration config;
time_t systemUptime = 0;
#ifdef BUOY
unsigned long timeLEDoff = 0, timeLEDon = 0;
#endif

using namespace fw::settings;

static unsigned seen;

static void print(const Refused &refused)
{
    ++seen;
    printf("  %s", refused.in.key);
    if (refused.in.rows)
        printf("/%u", refused.row + 1);
    printf(" %s: %s", refused.field.key, issueName(refused.issue));
    alignas(8) uint8_t draft[maxDraft];
    readLive(refused.in.group, reinterpret_cast<const char *>(&config) + refused.in.offset + refused.row * refused.in.rowSize,
             draft, refused.row);
    size_t length;
    if (refused.field.store != Store::Chars)
        printf(" %g\n", numberOf(refused.field, draft));
    else if (const char *text = textOf(refused.field, draft, length))
        printf(" \"%.*s\"\n", static_cast<int>(length), text);
}

static void check(const char *what)
{
    printf(" %s\n", what);
    const Configuration before = config;
    seen = 0;
    const unsigned count = checkSettings(config, print);
    assert(count == seen && !memcmp(&before, &config, sizeof(config)));
}

static void load(const std::string &file)
{
    memset(static_cast<void *>(&config), 0, sizeof(config));
    new (&config) Configuration;
    LITTLEFS = {};
    // The keys without which it would be no settings file. The ones of the test come later and win.
    LITTLEFS.files["/default.cfg"] = "{\"WiFiMode\":0,\"rfMode\":0,\"igateMycall\":\"NOCALL\"," + file.substr(1);
    assert(loadConfiguration("/default.cfg", config));
}

// "group field issue" of everything that a change has made wrong.
static std::string changed(const Configuration &before)
{
    std::string all;
    const Configuration was = before, is = config;
    const unsigned count = checkChange(before, config, [](const Refused &refused, void *out) {
        *static_cast<std::string *>(out) += std::string(refused.in.key) + " " + refused.field.key + " " + issueName(refused.issue) + "\n";
    }, &all);
    assert(count == std::count(all.begin(), all.end(), '\n') && !memcmp(&was, &before, sizeof(was)) && !memcmp(&is, &config, sizeof(is)));
    return all;
}

static void checkChanges()
{
    static Configuration good;
    defaultConfig(config);
    good = config;
    assert(changed(good).empty());

    // The lowest interval of each report, and everything below it.
    const auto lowest = [](auto &live, unsigned min, const char *refused) {
        for (const unsigned value : {0u, 1u, min - 1, min, 65535u})
        {
            live = value;
            assert(changed(good) == (value < min ? refused : ""));
        }
        config = good;
    };
    lowest(config.igate_interval, 10, "igate_beacon interval out_of_range\n");
    lowest(config.digi_interval, 10, "digi_beacon interval out_of_range\n");
    lowest(config.wx_interval, 10, "weather interval out_of_range\n");
    lowest(config.tlm0_data_interval, 10, "telemetry interval out_of_range\n");
    lowest(config.tlm0_info_interval, 10, "telemetry names_interval out_of_range\n");
    config.trk_gps = false;
    good = config;
    lowest(config.trk_interval, 5, "tracker_position interval out_of_range\n");

    // A value that nobody uses may be anything, until the change after which it counts.
    config.trk_gps = config.trk_smartbeacon = true;
    config.trk_interval = 0;
    assert(changed(good).empty());
    static Configuration hidden;
    hidden = config;
    config.trk_smartbeacon = false;
    assert(changed(hidden) == "tracker_position interval out_of_range\n");

    // What was wrong before does not stop other changes, but no change may set another wrong value.
    config = good;
    config.digi_interval = 3;
    static Configuration old;
    old = config;
    config.digi_en = !config.digi_en;
    assert(changed(old).empty());
    config.digi_interval = 2;
    assert(changed(old) == "digi_beacon interval out_of_range\n");
    config.digi_interval = 600;
    assert(changed(old).empty());

    // A row of a list.
    config = good;
    config.sensor[SENSOR_NUMBER - 1].port = 255;
    const std::string found = changed(good);
    assert(found.find("sensor ") != std::string::npos);
    config = good;
}

// What a load puts right, so that the device neither hangs nor sends without a pause.
static void testMadeSafe()
{
    // A file without these keys.
    defaultConfig(config);
    const Configuration factory = config;
    const auto same = [&] {
        assert(config.igate_interval == factory.igate_interval && config.digi_interval == factory.digi_interval);
        assert(config.trk_maxinterval == factory.trk_maxinterval && config.trk_mininterval == factory.trk_mininterval);
        assert(config.trk_slowinterval == factory.trk_slowinterval && config.wx_interval == factory.wx_interval);
        assert(config.tlm0_data_interval == factory.tlm0_data_interval && config.tlm0_info_interval == factory.tlm0_info_interval);
        assert(config.msg_interval == factory.msg_interval && config.pwr_sleep_interval == factory.pwr_sleep_interval);
#ifndef LORA_TRACKER // It has its own.
        assert(config.trk_interval == factory.trk_interval);
#endif
    };
    load("{\"msgEnable\":true}");
    same();

    // The web pages take each value that a load has raised, but not a smaller one.
    static const char *const keys[] = {"igateINV", "digiINV", "trkINV", "trkMaxInv", "trkMinInv", "trkSlowInv",
                                       "wxInv", "tlmInfoInv", "tlmDataInv", "msgInterval"};
    static unsigned refused;
    static const auto count = [](const Refused &found) {
        const std::string key = found.field.key;
        refused += key.find("interval") != std::string::npos || key == "ack_timeout";
    };
    for (const char *smart : {"false", "true"})
    {
        std::string file = std::string("{\"msgEnable\":true,\"trkGPS\":true,\"trkSmart\":") + smart;
        for (const char *key : keys)
            file += std::string(",\"") + key + "\":0";
        load(file + "}");
        refused = 0;
        checkSettings(config, count);
        assert(!refused);
        --config.igate_interval, --config.digi_interval, --config.wx_interval, --config.msg_interval;
        --config.tlm0_info_interval, --config.tlm0_data_interval, --config.trk_interval;
        --config.trk_maxinterval, --config.trk_mininterval, --config.trk_slowinterval;
        checkSettings(config, count);
        assert(refused == (config.trk_smartbeacon ? 9 : 7));
    }
    load("{\"igateINV\":11,\"trkMinInv\":2,\"pwrSleep\":1}");
    assert(config.igate_interval == 11 && config.trk_mininterval == 2 && config.pwr_sleep_interval == 1);
    load("{\"pwrSleep\":0}");
    assert(config.pwr_sleep_interval == factory.pwr_sleep_interval);
    // Nothing ever clears the bits 32 and 64, so mode C would not sleep.
    load("{\"pwrSleepAct\":255}");
    assert(config.pwr_sleep_activate == 159);

    // A load leaves the pins that the web pages take.
    for (int pin = -1; pin < 49; ++pin)
    {
        const std::string number = std::to_string(pin);
        load("{\"rfNSS\":" + number + ",\"cnt1IO\":" + number + ",\"uart1RTS\":" + number + "}");
        const int8_t want = usablePin(pin) ? pin : -1;
        assert(config.rf.nss_gpio == want && config.counter1_gpio == want && config.uart1_rts_gpio == want);
    }
}

int main(int argc, char **argv)
{
    memset(static_cast<void *>(&config), 0, sizeof(config));
    new (&config) Configuration;
    defaultConfig(config);
    check("factory");
    for (int i = 1; i < argc; ++i)
    {
        std::stringstream file;
        file << std::ifstream(argv[i]).rdbuf();
        load(file.str());
        check(argv[i] + sizeof("../config/") - 1);
    }

    testMadeSafe();

    // Each row and both ends of the table are looked at.
    defaultConfig(config);
    const unsigned good = checkSettings(config, [](const Refused &) {});
    config.rf.type = 200;
    config.sensor[SENSOR_NUMBER - 1].port = 255;
    config.path[3][0] = 0;
    config.uart1_enable = true;
    config.uart1_baudrate = 1234567;
    static unsigned radio, sensor, uart;
    const unsigned bad = checkSettings(config, [](const Refused &refused) {
        const std::string key = refused.in.key;
        radio += key == "radio" && refused.issue == Issue::NotAnOption && !strcmp(refused.field.key, "chip");
        sensor += key == "sensor" && refused.row == SENSOR_NUMBER - 1;
        uart += key == "uart" && refused.row == 1 && !strcmp(refused.field.key, "baud_rate");
    });
    assert(bad > good && radio == 1 && sensor >= 1 && uart == 1);
    checkChanges();
}
