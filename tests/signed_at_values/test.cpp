#include "Arduino.h"
#include "config.h"
#include "config/groups.h"
#include "at_command.h"
#include "main.h"
#include "radio_state.h"
#include "messaging/owner_acts.h"
#include "signed_commands.h"
#include "stdlib_noniso.h"
#include "network/wifi_scan.h"
#include <string>

using namespace fw::signed_at;
using namespace fw::settings;

Configuration config;
uint8_t wifiModeEffective() { return config.wifi_mode; }
static Configuration before, flash;

// The host C library lacks these two ESP32 integer conversion functions.
extern "C" char *itoa(int value, char *out, int base) { return ltoa(value, out, base); }
extern "C" char *utoa(unsigned int value, char *out, int base) { return ultoa(value, out, base); }

bool fw::settings::save()
{
    flash = config;
    return true;
}

// Only orders that do not come by message need it.
fw::signed_at::OwnerActs::OwnerActs() { std::abort(); }
fw::signed_at::OwnerActs::~OwnerActs() {}
fw::network::ScanLease::ScanLease(uint32_t) : held_(false) {}
fw::network::ScanLease::~ScanLease() {}

// As in src/messaging/signed_at.cpp.
struct Handler final : Executor
{
    void run(const char *command, char *reply, size_t size) override
    {
        snprintf(reply, size, "%s", handleATCommand(command, AtSource::Message, 0).c_str());
    }
    bool accept(char *problem, size_t size) override
    {
        std::string all;
        checkChange(before, config, [](const Refused &refused, void *out) {
            auto &text = *static_cast<std::string *>(out);
            if (text.empty())
                text = std::string(refused.in.key) + " " + refused.field.key + " " + issueName(refused.issue);
        }, &all);
        if (all.empty())
            return true;
        config = before;
        snprintf(problem, size, "%s", all.c_str());
        return false;
    }
};

static std::string send(const std::string &commands, Source source)
{
    Handler handler;
    before = config;
    const Outcome outcome = runCommands(1, commands.c_str(), handler, source);
    if (outcome.refused)
        config = before; // As the session does it.
    return outcome.reply;
}

static bool unchanged(const Configuration &old) { return !memcmp(&config, &old, sizeof(old)) && !memcmp(&flash, &old, sizeof(old)); }

static void checkIntervals()
{
    static Configuration old;
    config.trk_gps = false; // So that the plain interval of the tracker counts.
    old = flash = config;
    const struct { const char *interval, *switches; int min; } reports[] = {
        {"DIGI_INTERVAL", "AT+DIGI_EN=1^AT+DIGI_BCN=1^", 10}, {"IGATE_INTERVAL", "AT+IGATE_BCN=1^", 10}, {"TRK_INTERVAL", "AT+TRK_EN=1^", 5},
        {"WX_INTERVAL", "AT+WX_EN=1^", 10}, {"TLM0_DATA_INTERVAL", "AT+TLM0_EN=1^", 10}, {"TLM0_INFO_INTERVAL", "AT+TLM0_EN=1^", 10}};
    for (const Source source : {Source::Plain, Source::Signed})
        for (const auto &report : reports)
            // 65536 becomes 0 in the setting.
            for (const std::string &value : {std::string("0"), std::string("1"), std::string(), std::string("x"), std::string("-65536"), std::string("65536"),
                                             std::to_string(report.min - 1), std::to_string(report.min)})
            {
                const bool good = value == std::to_string(report.min);
                const std::string reply = send(std::string(report.switches) + "AT+" + report.interval + "=" + value + "^AT+SAVECONFIG", source);
                if (source == Source::Plain)
                {
                    // How often this station sends is for the owner only.
                    assert(reply.find(" NOT ALLOWED") != std::string::npos && unchanged(old));
                    continue;
                }
                if ((reply.find("NOT DONE, ") == std::string::npos) != good || (!good && !unchanged(old)))
                {
                    printf("%s=%s: %s\n", report.interval, value.c_str(), reply.c_str());
                    abort();
                }
                assert(!good || reply.find("Configuration Saved") != std::string::npos);
                config = flash = old;
            }
    // The three intervals of SmartBeacon.
    config.trk_gps = config.trk_smartbeacon = true;
    old = flash = config;
    for (const char *name : {"TRK_SLOWINTERVAL", "TRK_MAXINTERVAL", "TRK_MININTERVAL"})
        assert(send(std::string("AT+") + name + "=0^AT+SAVECONFIG", Source::Signed).find("#001 NOT DONE, ") == 0 && unchanged(old));
    // The way around: the interval first, while nobody uses it, and then the switch.
    config.trk_interval = flash.trk_interval = 0;
    old = config;
    assert(send("AT+TRK_SMARTBEACON=0^AT+SAVECONFIG", Source::Signed) == "#001 NOT DONE, tracker_position interval out_of_range" && unchanged(old));
    assert(send("AT+TRK_GPS=0", Source::Signed) == "#001 NOT DONE, tracker_position interval out_of_range" && unchanged(old));
    config.trk_interval = flash.trk_interval = 600;
}

// The way to the web pages and the brightness of the warning are for the owner only.
static void checkOwnersSettings()
{
    config.wifi_mode = 3;
    config.disp_brightness = 200;
    config.oled_timeout = 60;
    config.oled_enable = true;
    static Configuration old;
    old = flash = config;
    for (const char *command : {"AT+WIFI_MODE=0", "AT+WIFI_POWER=8", "AT+WIFI0EN=0", "AT+WIFI4EN=0", "AT+DISP_BRIGHTNESS=0", "AT+DIM=0", "AT+CONTRAST=0", "AT+OLED_TIMEOUT=1", "AT+OLED_ENABLE=0",
                                "AT+INET2RF=1", "AT+IGATE_FILTER=t/p", "AT+TRK_EN=1", "AT+WX_EN=1", "AT+TLM0_EN=1", "AT+IGATE_LOC2RF=1",
                                "AT+RF_EN=1", "AT+RF1_EN=1", "AT+RF_EN=0", "AT+RF_EN?", "AT+RF_MODE=1", "AT+RF1_MODE=1", "AT+DIGI_EN=1", "AT+DIGI_AUTO=1", "AT+RF_POWER=22", "AT+RF1_POWER=30", "AT+RF_LNA=0", "AT+RF1_LNA=0"})
        assert(send(std::string("AT+DIGI_BCN=1^") + command, Source::Plain) == "0/2 NOT ALLOWED" && unchanged(old));
    assert(send("AT+DISP_BRIGHTNESS=100", Source::Signed) == "#001 1/1 OK" && config.disp_brightness == 100);
    assert(send("AT+OLED_ENABLE=0", Source::Signed) == "#001 1/1 OK" && !config.oled_enable);
    assert(send("AT+OLED_TIMEOUT=-1", Source::Signed).find("#001 NOT DONE, ") == 0 && config.oled_timeout == 60);
    assert(send(std::string("AT+TRIAL=") + std::string(trialHashChars, '0') + "^AT+WIFI_MODE=1", Source::Signed) == "#001 1/1 OK" && config.wifi_mode == 1);
}

static void checkControls()
{
    strcpy(config.igate_comment, "old");
    static Configuration old;
    old = flash = config;
    for (const Source source : {Source::Plain, Source::Signed})
        for (const char *name : {"IGATE_COMMENT", "DIGI_STATUS", "TRK_COMMENT", "WX_COMMENT", "TLM0_COMMENT", "IGATE_FILTER", "TRK_ITEM"})
            for (const char *bad : {"a\r\nb", "\x1b[2J", "a\x7f", "\t"})
                assert(send(std::string("AT+") + name + "=" + bad + "^AT+SAVECONFIG", source).find("0/2 NOT ALLOWED") != std::string::npos && unchanged(old));
    assert(send("AT+IGATE_COMMENT=\xe0\xb8\x81", Source::Plain) == "1/1 OK" && !strcmp(config.igate_comment, "\xe0\xb8\x81"));
}

int main()
{
    // Only a few settings matter here, so there is no need for the factory settings of a board.
    config.digi_interval = config.igate_interval = config.wx_interval = config.trk_interval = 600;
    config.tlm0_data_interval = config.tlm0_info_interval = 600;
    config.trk_slowinterval = 600;
    config.trk_maxinterval = 30;
    config.trk_mininterval = 10;
    config.trk_lspeed = 3;
    config.trk_hspeed = 80;
    config.trk_minangle = 25;
    checkIntervals();
    checkOwnersSettings();
    checkControls();
    puts("Commands of messages keep the rules of the settings");
}
