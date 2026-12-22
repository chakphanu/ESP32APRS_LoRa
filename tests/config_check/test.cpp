// Prints what checkSettings() finds in the factory settings and in the given files.
#include "config.h"
#include "LITTLEFS.h"
#include "config/groups.h"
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
    LITTLEFS.files["/default.cfg"] = file;
    assert(loadConfiguration("/default.cfg", config));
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
}
