// No setting, file or command gives a board more drive than its PA stands.
#include "main.h"
#include "LibAPRSesp.h"
#include "LITTLEFS.h"
#include "radio_hooks.h"
#include "app/statistics.h"
#include "board/radio_drive.h"
#include "commands/setting_commands.h"
#include "config_paths.h"
#include "config_persistence.h"
#include "radio/setup.h"
#include "settings/groups.h"
#include <ArduinoJson.h>
#include <cassert>
#include <cstdio>
#include <string>

using namespace fw::settings;

fs::LITTLEFSFS LITTLEFS;
Configuration config;
statusType status;
unsigned long clockMs = 1000;
unsigned long millis() { return clockMs; }
static int handed = -128; // The power that the radio library has got.
bool APRS_init(uint8_t, const fw::radio::RadioSettings &settings)
{
    handed = settings.power;
    return true;
}
bool APRS_txUnderWay(uint8_t) { return false; }

static LoadResult start(int stored)
{
    static Configuration written;
    written = config;
    written.rf.power = stored;
    assert(saveConfiguration(fw::config_paths::primaryFile, written));
    return loadConfiguration(fw::config_paths::primaryFile, config);
}

static bool allowed(int power)
{
    RadioConfig draft = config.rf;
    draft.power = power;
    return check(radioGroup, find(radioGroup, "power"), &draft) == Issue::None;
}

static std::string at(int power)
{
    Edit edit;
    const std::string command = "AT+RF_POWER=" + std::to_string(power);
    return std::string(fw::at::settingCommand(fw::at::parse(command.c_str()), config, AtSource::Serial)->c_str());
}

int main()
{
    config.rf.en = true;
    config.rf.type = RF_TYPE;
    config.rf.mode = RF_MODE_LoRa;
    config.rf.freq = 433.775F;
    config.rf.bw = 125;
    config.rf.sf = 9;
    config.rf.cr = 5;
    config.rf.preamble = 8;
    config.rf.max_power = 30;
    assert(!start(2).converted && !start(HIGHEST).converted);
    assert(allowed(HIGHEST) && !allowed(HIGHEST + 1) && !allowed(HIGHEST + 5));

    // A stored power above it goes down once, and the file with it.
    const LoadResult high = start(HIGHEST + 3);
    if (fw::board::radioDrive(1).highest == HIGHEST)
        assert(high.converted && high.lowered == 1 && config.rf.power == HIGHEST);
    else
    {
        // The library refuses a power that the chip does not have, and the radio only receives.
        // It must not start to send because of us, but the owner is told why.
        assert(!high.converted && !high.lowered && config.rf.power == HIGHEST + 3);
        assert(initialize());
        fw::radio::startRadios();
        assert(handed == HIGHEST + 3 && fw::radio::unfitSetting(1) == std::string("power") && !fw::radio::setupHeld(1));
    }
    config.rf.power = 10;
    assert(!start(10).lowered);

    assert(initialize());
    fw::radio::startRadios();
    assert(handed == 10);
    assert(at(HIGHEST + 1) == "ERR" && config.rf.power == 10);
    assert(at(HIGHEST) == "OK" && config.rf.power == HIGHEST);

    // Whatever writes the settings: the radio gets no more, and no later than here.
    if (fw::board::radioDrive(1).highest == HIGHEST)
    {
        {
            Edit edit;
            config.rf.power = HIGHEST + 1;
        }
        fw::radio::startRadios();
        assert(handed == HIGHEST);
        uint32_t seen = UINT32_MAX;
        assert(!radioReadSettings(&seen, [](const fw::radio::RadioSettings *) { std::abort(); }));
        assert(at(10) == "OK");
        fw::radio::startRadios();
        assert(handed == 10 && radioReadSettings(&seen, [](const fw::radio::RadioSettings *) {}));
    }
    printf("Highest drive of %d dBm passed\n", HIGHEST);
}
