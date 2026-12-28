#include "Arduino.h"
#include "config.h"
#include "at_command.h"
#include "WiFi.h"
#include "main.h"
#include "messaging/owner_acts.h"
#include "network/wifi_scan.h"
#include "radio_state.h"
#include "settings/groups.h"
#include "stdlib_noniso.h"
#include <cstring>
#include <string>
#include <utility>
#ifdef LOG_FILE
#include "storage/log_store.h"
#include <string>
#endif

Configuration config;
static bool saveSucceeds = true;
static unsigned saveCalls;
static unsigned loadCalls;
static unsigned checks;
static Configuration beforeTrial;

// The end of a stranger's trial brings the old settings back.
static bool trialRuns = false, ownerActs = false;
fw::signed_at::OwnerActs::OwnerActs()
{
    assert(!fw::settings::editLocked && !ownerActs);
    ownerActs = true;
    if (std::exchange(trialRuns, false))
        config = beforeTrial;
}
fw::signed_at::OwnerActs::~OwnerActs()
{
    assert(!fw::settings::editLocked);
    ownerActs = false;
}

// The mutex itself is in tests/access_point.
fw::network::ScanLease::ScanLease(uint32_t waitMs) : held_(!scanElsewhere && !scanLeased)
{
    assert(waitMs == 0); // A command does not wait.
    if (held_)
        scanLeased = true;
}
fw::network::ScanLease::~ScanLease()
{
    if (held_)
        scanLeased = false;
}

// The host C library lacks these two ESP32 integer conversion functions.
extern "C" char *itoa(int value, char *out, int base)
{
    return ltoa(value, out, base);
}

extern "C" char *utoa(unsigned int value, char *out, int base)
{
    return ultoa(value, out, base);
}

bool saveConfiguration(const char *, const Configuration &)
{
    std::abort();
}

bool fw::settings::save()
{
    assert(!editLocked);
    ++saveCalls;
    return editAvailable && saveSucceeds;
}

LoadResult loadConfiguration(const char *, Configuration &)
{
    ++loadCalls;
    return {true};
}

static bool alwaysAP = false; // As on a BUOY, or after a power-on reset.
uint8_t wifiModeEffective() { return config.wifi_mode | (alwaysAP ? WIFI_AP_FIX : 0); }

static void assertPrimaryModemUnchanged(const Configuration &before)
{
    assert(config.rf.en == before.rf.en);
    assert(config.rf.type == before.rf.type);
    assert(config.rf.mode == before.rf.mode);
    assert(config.rf.freq == before.rf.freq);
    assert(config.rf.freq_offset == before.rf.freq_offset);
    assert(config.rf.bw == before.rf.bw);
    assert(config.rf.br == before.rf.br);
    assert(config.rf.sf == before.rf.sf);
    assert(config.rf.cr == before.rf.cr);
    assert(config.rf.sync == before.rf.sync);
    assert(config.rf.power == before.rf.power);
    assert(config.rf.preamble == before.rf.preamble);
    assert(config.rf.lna == before.rf.lna);
    assert(config.rf.ax25 == before.rf.ax25);
    assert(config.rf.shaping == before.rf.shaping);
    assert(config.rf.encoding == before.rf.encoding);
    assert(config.rf.rx_boost == before.rf.rx_boost);
    assert(config.rf.cad == before.rf.cad);
    assert(config.rf.tx_gpio == before.rf.tx_gpio);
    assert(config.rf.tx_active == before.rf.tx_active);
}

#ifdef RF2
static void assertSecondaryModemUnchanged(const Configuration &before)
{
    assert(config.rf1.en == before.rf1.en);
    assert(config.rf1.type == before.rf1.type);
    assert(config.rf1.mode == before.rf1.mode);
    assert(config.rf1.freq == before.rf1.freq);
    assert(config.rf1.freq_offset == before.rf1.freq_offset);
    assert(config.rf1.bw == before.rf1.bw);
    assert(config.rf1.br == before.rf1.br);
    assert(config.rf1.sf == before.rf1.sf);
    assert(config.rf1.cr == before.rf1.cr);
    assert(config.rf1.sync == before.rf1.sync);
    assert(config.rf1.power == before.rf1.power);
    assert(config.rf1.preamble == before.rf1.preamble);
    assert(config.rf1.lna == before.rf1.lna);
    assert(config.rf1.ax25 == before.rf1.ax25);
    assert(config.rf1.shaping == before.rf1.shaping);
    assert(config.rf1.encoding == before.rf1.encoding);
    assert(config.rf1.rx_boost == before.rf1.rx_boost);
    assert(config.rf1.cad == before.rf1.cad);
    assert(config.rf1.tx_gpio == before.rf1.tx_gpio);
    assert(config.rf1.tx_active == before.rf1.tx_active);
}
#endif

static void expect(const String &command, const char *expected)
{
    const Configuration before = config;
    const String actual = handleATCommand(command, AtSource::Serial);
    assert(!fw::settings::editLocked);
    if (actual != expected)
    {
        fprintf(stderr, "%s: expected [%s], received [%s]\n", command.c_str(), expected, actual.c_str());
        std::abort();
    }
    if (command.startsWith("AT+RF1_"))
        assertPrimaryModemUnchanged(before);
#ifdef RF2
    if (command.startsWith("AT+RF_"))
        assertSecondaryModemUnchanged(before);
#endif
    ++checks;
}

template<typename T, typename V>
static void setting(const char *name, const char *input, const char *output, const T &field, V value)
{
    const unsigned before = fw::settings::editAcquisitions;
    expect(String(name) + "=" + input, "OK");
    assert(fw::settings::editAcquisitions == before + 1);
    assert(field == static_cast<T>(value));
    const unsigned reads = fw::settings::readAcquisitions;
    expect(String(name) + "?", output);
    assert(fw::settings::editAcquisitions == before + 1);
    assert(fw::settings::readAcquisitions == reads + 1);
}

// Every pin command reaches its own field of the named radio.
static void testRadioPins(const char *radioName, RadioConfig &radio)
{
    const struct { const char *name; int8_t &pin; } pins[] = {
        {"TX_GPIO", radio.tx_gpio}, {"RX_GPIO", radio.rx_gpio}, {"DIO1_GPIO", radio.dio1_gpio},
        {"RESET_GPIO", radio.reset_gpio}, {"DIO0_GPIO", radio.dio0_gpio}, {"DIO2_GPIO", radio.dio2_gpio},
        {"NSS_GPIO", radio.nss_gpio}, {"SCLK_GPIO", radio.sclk_gpio}, {"MISO_GPIO", radio.miso_gpio},
        {"MOSI_GPIO", radio.mosi_gpio}};
    const struct { const char *name; bool &level; } levels[] = {
        {"TX_ACTIVE", radio.tx_active}, {"RX_ACTIVE", radio.rx_active},
        {"RESET_ACTIVE", radio.reset_active}, {"NSS_ACTIVE", radio.nss_active}};
    const Configuration before = config;

    int value = 11;
    for (const auto &item : pins)
    {
        const String name = String(radioName) + item.name;
        const String text(++value);
        setting(name.c_str(), text.c_str(), text.c_str(), item.pin, value);
        // No such pin, or the flash memory is on it.
        for (const char *bad : {"-2", "24", "28", "49", "99", "128", "256", "12.5", "x", ""})
            expect(name + "=" + bad, "ERR");
    }
    value = 11;
    for (const auto &item : pins)
        assert(item.pin == ++value);
    setting((String(radioName) + "TX_GPIO").c_str(), "-1", "-1", radio.tx_gpio, -1);
    for (const auto &item : levels)
        for (const char *text : {"1", "0", "1"})
        {
            for (const auto &other : levels)
                other.level = *text == '0';
            setting((String(radioName) + item.name).c_str(), text, text, item.level, *text == '1');
            for (const auto &other : levels)
                assert(other.level == (&other == &item ? *text == '1' : *text == '0'));
        }
    config = before;
}

static void testSecondaryRadio()
{
#ifdef RF2
    setting("AT+RF1_TX_GPIO", "14", "14", config.rf1.tx_gpio, 14);
    setting("AT+RF1_TX_ACTIVE", "0", "0", config.rf1.tx_active, false);
    setting("AT+RF1_EN", "1", "1", config.rf1.en, true);
    setting("AT+RF1_EN", "0", "0", config.rf1.en, false);
    expect("AT+RF1_EN=2", "ERR");
    expect("AT+RF1_EN=01", "ERR");
    expect("AT+RF1_EN=1?", "ERR");
    expect("AT+RF1_EN= 1", "ERR");
    assert(!config.rf1.en);
    setting("AT+RF1_TYPE", "5", "5", config.rf1.type, RF_SX1268);
    setting("AT+RF1_MODE", "4", "4", config.rf1.mode, RF_MODE_GFSK);
    setting("AT+RF1_FREQ", "434.12503", "434.12503", config.rf1.freq, 434.12503f);
    setting("AT+RF1_FREQ_OFFSET", "125", "125", config.rf1.freq_offset, 125);
    setting("AT+RF1_FREQ_OFFSET", "-1000000", "-1000000", config.rf1.freq_offset, -RF_FREQ_OFFSET_MAX);
    setting("AT+RF1_FREQ_OFFSET", "1000000", "1000000", config.rf1.freq_offset, RF_FREQ_OFFSET_MAX);
    setting("AT+RF1_BW", "234.3", "234.30", config.rf1.bw, 234.3f);
    setting("AT+RF1_BR", "19.2", "19.20", config.rf1.br, 19.2f);
    setting("AT+RF1_SF", "9", "9", config.rf1.sf, 9);
    setting("AT+RF1_CR", "7", "7", config.rf1.cr, 7);
    setting("AT+RF1_SYNC", "52", "52", config.rf1.sync, 52);
    setting("AT+RF1_POWER", "17", "17", config.rf1.power, 17);
    setting("AT+RF1_PREAMABLE", "8", "8", config.rf1.preamble, 8);
    setting("AT+RF1_LNA", "3", "3", config.rf1.lna, 3);
    setting("AT+RF1_AX25", "0", "0", config.rf1.ax25, false);
    setting("AT+RF1_AX25", "1", "1", config.rf1.ax25, true);
    setting("AT+RF1_SHAPING", "2", "2", config.rf1.shaping, 2);
    setting("AT+RF1_ENCODING", "2", "2", config.rf1.encoding, 2);
    setting("AT+RF1_RX_BOOST", "0", "0", config.rf1.rx_boost, false);
    setting("AT+RF1_RX_BOOST", "1", "1", config.rf1.rx_boost, true);
    setting("AT+RF1_CAD", "0", "0", config.rf1.cad, false);
    setting("AT+RF1_CAD", "1", "1", config.rf1.cad, true);
    expect("AT+RF1_FREQ_OFFSET_EXTRA=0", "ERR");
    expect("AT+RF1_FREQ_EXTRA?", "ERR");
    expect("AT+RF1_FREQ?extra", "ERR");
    expect("AT+RF1_FREQ?=434", "ERR");
    expect("AT+RF1_FREQ?", "434.12503");
#else
    const char *const fields[] = {
        "EN", "TYPE", "MODE", "FREQ", "FREQ_OFFSET", "BW", "BR", "SF", "CR",
        "SYNC", "POWER", "PREAMABLE", "LNA", "AX25", "SHAPING", "ENCODING",
        "RX_BOOST", "CAD", "TX_GPIO", "TX_ACTIVE"
    };
    for (const char *field : fields)
    {
        const String name = String("AT+RF1_") + field;
        expect(name + "?", "ERR");
        expect(name + "=1", "ERR");
    }
#endif
}

static void testRadio()
{
    // Configure the secondary modem first, then write distinct primary values.
    testSecondaryRadio();
    setting("AT+RF_EN", "1", "1", config.rf.en, true);
    setting("AT+RF_EN", "0", "0", config.rf.en, false);
    expect("AT+RF_EN=2", "ERR");
    expect("AT+RF_EN=01", "ERR");
    expect("AT+RF_EN=1?", "ERR");
    expect("AT+RF_EN= 1", "ERR");
    assert(!config.rf.en);
    setting("AT+RF_EN", "1", "1", config.rf.en, true);
    setting("AT+RF_TYPE", "4", "4", config.rf.type, RF_SX1262);
    setting("AT+RF_MODE", "1", "1", config.rf.mode, RF_MODE_LoRa);
    setting("AT+RF_FREQ", "433.37503", "433.37503", config.rf.freq, 433.37503f);
    setting("AT+RF_FREQ_OFFSET", "-125", "-125", config.rf.freq_offset, -125);
    setting("AT+RF_FREQ_OFFSET", "1000000", "1000000", config.rf.freq_offset, RF_FREQ_OFFSET_MAX);
    setting("AT+RF_FREQ_OFFSET", "-1000000", "-1000000", config.rf.freq_offset, -RF_FREQ_OFFSET_MAX);
    setting("AT+RF_BW", "125", "125.00", config.rf.bw, 125.0f);
    setting("AT+RF_BR", "9.6", "9.60", config.rf.br, 9.6f);
    setting("AT+RF_SF", "12", "12", config.rf.sf, 12);
    setting("AT+RF_CR", "5", "5", config.rf.cr, 5);
    setting("AT+RF_SYNC", "18", "18", config.rf.sync, 18);
    setting("AT+RF_POWER", "-4", "-4", config.rf.power, -4);
    setting("AT+RF_PREAMABLE", "16", "16", config.rf.preamble, 16);
    setting("AT+RF_LNA", "2", "2", config.rf.lna, 2);
    setting("AT+RF_AX25", "1", "1", config.rf.ax25, true);
    setting("AT+RF_AX25", "0", "0", config.rf.ax25, false);
    setting("AT+RF_SHAPING", "1", "1", config.rf.shaping, 1);
    setting("AT+RF_ENCODING", "2", "2", config.rf.encoding, 2);
    setting("AT+RF_RX_BOOST", "1", "1", config.rf.rx_boost, true);
    setting("AT+RF_RX_BOOST", "0", "0", config.rf.rx_boost, false);
    setting("AT+RF_CAD", "1", "1", config.rf.cad, true);
    setting("AT+RF_CAD", "0", "0", config.rf.cad, false);
    setting("AT+RF_TX_GPIO", "12", "12", config.rf.tx_gpio, 12);
    setting("AT+RF_TX_ACTIVE", "1", "1", config.rf.tx_active, true);

    testRadioPins("AT+RF_", config.rf);
#ifdef RF2
    testRadioPins("AT+RF1_", config.rf1);
#endif

    // Repeat secondary commands against the configured primary modem.
    testSecondaryRadio();
    expect("AT+RF_FREQ?", "433.37503");
    expect("AT+RF_FREQ_OFFSET?", "-1000000");
    expect("AT+RF_BW?", "125.00");
    expect("AT+RF_TYPE?", "4");
    expect("AT+RF_MODE?", "1");
    setting("AT+RF2INETFILTER", "7", "7", config.rf2inetFilter, 7);
    expect("AT+RF_FREQ_OFFSET_EXTRA=0", "ERR");
    expect("AT+RF_FREQ_EXTRA?", "ERR");
    expect("AT+RF_FREQ?extra", "ERR");
    expect("AT+RF_FREQ?=433", "ERR");
    expect("AT+RF_FREQ?", "433.37503");
}

static void testDispatch()
{
    expect("AT", "OK");
    expect(" \r\nAT\r\n ", "OK");
    expect("at", "");
    expect("NOT AT", "");
    expect("AT+UNKNOWN?", "ERR");
    expect("AT+CHIPID?", "1234ABCDEF01");
    ESP.mac = 0x12340ABCDEF0ULL;
    expect("AT+CHIPID?", "12340ABCDEF0");
    ESP.mac = 0x00AB00000001ULL;
    expect("AT+CHIPID?", "00AB00000001");
    ESP.mac = 0;
    expect("AT+CHIPID?", "000000000000");
    ESP = {};
    expect("AT+WIFI_STATUS?", "WiFi Status: Connected");
    expect("AT+WIFI_DISCONNECT", "WiFi Disconnected");
    expect("AT+WIFI_STATUS?", "WiFi Status: Disconnected");
    config.wifi_mode = WIFI_AP_FIX;
    expect("AT+WIFI?", "Mode:AP,SSID:,RSSI:-51dBm"); // No name of a network that it is not in.
    expect("AT+WIFI_CONNECT", "WiFi Reconnecting");
    expect("AT+WIFI_STATUS?", "WiFi Status: Connected");
    // The configuration has the numbers of AP and STA the other way round than the library.
    config.wifi_mode = WIFI_AP_FIX;
    expect("AT+WIFI?", "Mode:AP,SSID:Mock AP,RSSI:-51dBm");
    config.wifi_mode = WIFI_AP_STA_FIX;
    expect("AT+WIFI?", "Mode:AP+STA,SSID:Mock AP,RSSI:-51dBm");
    config.wifi_mode = WIFI_STA_FIX;
    // The state has the access point that is always on, the setting does not.
    alwaysAP = true;
    expect("AT+WIFI?", "Mode:AP+STA,SSID:Mock AP,RSSI:-51dBm");
    expect("AT+WIFI_MODE?", "2");
    alwaysAP = false;
    const unsigned before = fw::settings::editAcquisitions;
    const unsigned reads = fw::settings::readAcquisitions;
    expect("AT+WIFI?", "Mode:STA,SSID:Mock AP,RSSI:-51dBm");
    assert(fw::settings::readAcquisitions == reads + 1);
    config.igate_en = true;
    config.digi_en = true;
    expect("AT+MODE?", "MODE: IGATE,DIGI");
    assert(fw::settings::readAcquisitions == reads + 2);
    assert(fw::settings::editAcquisitions == before);

    scanElsewhere = true; // taskNetwork is in WiFiMulti.run().
    expect("AT+WIFI_SCAN", "ERR: WiFi busy");
    assert(WiFi.scans == 0 && WiFi.deletes == 0);
    scanElsewhere = false;
    expect("AT+WIFI_SCAN", "Scan Complete: 1 networks found.\n"
                          "1: Mock AP, RSSI: -51dBm, BSSID: 00:11:22:33:44:55, Channel: 6, Encryption: 3\n");
    WiFi.networks = 0;
    expect("AT+WIFI_SCAN", "Scan Complete: 0 networks found.\n");
    WiFi.networks = -1;
    expect("AT+WIFI_SCAN", "Scan Complete: -1 networks found.\n");
    assert(WiFi.scans == 3 && WiFi.deletes == 3 && !scanLeased);

    // One pair around the whole value goes. Every other quote belongs to it.
    expect("AT+WIFI_AP_SSID=\"Lab \"AP\"=1?\"", "OK");
    assert(!strcmp(config.wifi_ap_ssid, "Lab \"AP\"=1?"));
    expect("AT+WIFI_AP_SSID?", "Lab \"AP\"=1?");
    static constexpr const char *quoted[][2] = {{"pass\"word", "pass\"word"}, {"\"password", "\"password"}, {"password\"", "password\""}, {"\"pass\"word\"", "pass\"word"},
                                                {"\"\"password\"\"", "\"password\""}, {"\"\"", ""}};
    for (const auto &pair : quoted)
    {
        expect(String("AT+WIFI0PASS=") + pair[0], "OK");
        expect("AT+WIFI0PASS?", pair[1]);
    }
    expect("AT+TRK_SYMBOL=\"/\"\"", "OK"); // The rain cloud is a quote.
    expect("AT+TRK_SYMBOL?", "/\"");
    setting("AT+SYNCTIME", "1", "1", config.synctime, true);
    setting("AT+SYNCTIME", "0", "0", config.synctime, false);

    config.timeZone = 7;
    expect("AT+TIME?", "2026-12-20 12:34:56");
    expect("AT+TIME=2026-12-20 12:34:56", "Set Time: 2026-12-20 12:34:56");
    assert(mockRtc == 1797770096 - 7 * 3600);
    // A refused time leaves the clock alone.
    for (const char *time : {"", "now", "2026-12-20", "12:34:56", "2026-12-20 12", "2026-12-20 12:34:56x", "2026-12-20 12:34:56:00", "2026-12-20T12:34:56",
                             "26-12-20 12:34:56", "0-0-0 0:0:0", "2023-12-31 23:59:59", "2100-01-01 00:00:00", "2026-13-01 00:00:00", "2026-00-10 00:00:00",
                             "2026-02-29 00:00:00", "2026-04-31 00:00:00", "2026-04-00 00:00:00", "2026-12-20 24:00:00", "2026-12-20 12:60:00",
                             "2026-12-20 12:34:60", "2026-12-20 -1:34:56", "2026-12-20 12:34:", "20-12-2026 12:34:56", "1766234096", "12026-12-20 12:34:56"})
        expect(String("AT+TIME=") + time, "ERR");
    assert(mockRtc == 1797770096 - 7 * 3600);
    // The quotes of the documents, no seconds, single digits, and a leap day.
    expect("AT+TIME=\"2026-12-20 12:34\"", "Set Time: 2026-12-20 12:34:00");
    assert(mockRtc == 1797770096 - 56 - 7 * 3600);
    expect("AT+TIME=2028-2-29 1:02:03", "Set Time: 2028-02-29 01:02:03");
    assert(mockRtc == 1835398923 - 7 * 3600);

    for (const char *command : {"AT+RESET", "AT+RESTART"})
    {
        bool restarted = false;
        try {
            handleATCommand(command, AtSource::Serial);
        } catch (const RestartCalled &) {
            restarted = true;
        }
        assert(restarted && !fw::settings::editLocked);
    }

    expect("AT+SAVECONFIG", "Configuration Saved");
    saveSucceeds = false;
    expect("AT+SAVECONFIG", "Failed to Save Configuration");
    assert(saveCalls == 2);
    // The bare legacy command is unreachable after the AT prefix check.
    expect("LOADCONFIG", "");
    expect("AT+LOADCONFIG", "ERR");
    assert(loadCalls == 0);
}

// The sender of a command sees that a radio waits, and for what.
static void testRadioStatus()
{
    using fw::radio::LinkState;
    static constexpr const char *names[] = {"RF_",
#ifdef RF2
                                            "RF1_"
#endif
    };
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
    {
        const std::string prefix = names[i];
        const String query = ("AT+" + prefix + "STATUS?").c_str();
        RadioState &radio = radioState[i];
        expect(query, "in use");
        radio.unfit = "bandwidth";
        expect(query, ("in use, but " + prefix + "BW does not fit").c_str());
        radio.held = radio.pending = true;
        expect(query, ("waiting for " + prefix + "BW").c_str());
        // Every setting that can stop a radio has a command to put it right.
        for (unsigned field = 0; field < fw::settings::radioGroup.count; ++field)
        {
            radio.unfit = fw::settings::radioGroup.fields[field].key;
            const std::string answer = handleATCommand(query, AtSource::Mqtt).c_str(), name = answer.substr(strlen("waiting for "));
            // truncate is a flag, so it never fails to fit; it has no command.
            const bool none = !strcmp(radio.unfit, "pa_gain") || !strcmp(radio.unfit, "max_power") || !strcmp(radio.unfit, "lna_gain") ||
                              !strcmp(radio.unfit, "truncate");
            assert((handleATCommand(("AT+" + name + "?").c_str(), AtSource::Serial) != "ERR") == !none);
        }
        radio = {nullptr, false, true, {LinkState::Off, false, 0}};
        expect(query, "changing");
        radio.pending = false;
        expect(query, "off");
        radio.status = {LinkState::Off, false, -2}; // Between a failure and the next try.
        expect(query, "changing");
        radio.status = {LinkState::Failed, false, -2};
        expect(query, "failed, code -2");
        radio.status = {LinkState::Transmitting, true, -13};
        expect(query, "in use, only receiving, code -13");
        radio = {};
    }
    // The question is no edit, else it would answer "changing" to itself.
    const unsigned before = fw::settings::editAcquisitions;
    handleATCommand("AT+RF_STATUS?", AtSource::Serial);
    assert(fw::settings::editAcquisitions == before);
    expect("AT+RF_STATUS", "ERR");
    expect("AT+RF_STATUS=1", "ERR");
#ifndef RF2
    expect("AT+RF1_STATUS?", "ERR");
#endif
}

static void testTexts()
{
    // Without quotes too. They used to cost the first letter here.
    for (const char *value : {"\"MyNet\"", "MyNet"})
    {
        expect(String("AT+WIFI3SSID=") + value, "OK");
        expect("AT+WIFI3SSID?", "MyNet");
    }
    // The whole text has to fit. A call sign gets the form that the web page stores.
    const String full(std::string(sizeof(config.igate_host) - 1, 'h').c_str());
    expect("AT+IGATE_HOST=\" aprs.nakhonthai.net \"", "OK");
    expect("AT+IGATE_HOST?", "aprs.nakhonthai.net");
    expect("AT+IGATE_HOST=\" aprs.nakhonthai.netx \"", "ERR");
    expect("AT+IGATE_HOST?", "aprs.nakhonthai.net");
    expect("AT+NTP_HOST=\" aprs.nakhonthai.net \"", "OK");
    expect("AT+NTP_HOST?", "aprs.nakhonthai.net");
    expect("AT+NTP_HOST=\"                       \"", "ERR");
    expect("AT+WIFI3SSID=\" MyNet \"", "OK");
    expect("AT+WIFI3SSID?", " MyNet ");
    expect(String("AT+IGATE_HOST=") + full, "OK");
    expect("AT+TRK_SYMBOL=/>", "OK");
    expect("AT+TRK_MYCALL=n0call", "OK");
    expect("AT+TRK_SSID=9", "OK");
    const Configuration before = config;
    expect(String("AT+IGATE_HOST=") + full + "h", "ERR");
    for (const char *command : {"TRK_SYMBOL=/", "TRK_SYMBOL=/>>", "TRK_SYMBOL=\"\"", "TRK_SYMBOL=x>", "TRK_MYCALL=", "TRK_MYCALL=N0", "TRK_MYCALL=N0CALL-9",
                                "TRK_MYCALL=N0CALLABC", "TRK_COMMENT=a\tb", "IGATE_HOST=two words", "WIFI0PASS=1234567", "WIFI_AP_SSID=\"\"",
                                "WG_PEER_ADDRESS=two words"})
        expect(String("AT+") + command, "ERR");
    assert(!std::memcmp(&config, &before, sizeof(config)));
    expect("AT+TRK_SYMBOL?", "/>");
    expect("AT+TRK_MYCALL?", "N0CALL");
    std::memset(config.trk_comment, 'x', sizeof(config.trk_comment));
    expect("AT+TRK_COMMENT=\"\"", "OK");
    assert(config.trk_comment[sizeof(config.trk_comment) - 1] == 0);
}

// The answer to a value, over one channel. A refused one must leave every byte as it was.
static std::string ask(const char *command, AtSource source)
{
    const Configuration before = config;
    const String reply = handleATCommand(String("AT+") + command, source);
    assert(reply != "ERR" || !std::memcmp(&config, &before, sizeof(config)));
    return reply.c_str();
}

static void refuse(const char *command, AtSource source)
{
    if (ask(command, source) != "ERR")
    {
        fprintf(stderr, "%s was taken\n", command);
        std::abort();
    }
}

// The order of the owner stays, whenever the trial of a stranger would have ended.
static void testOwnerWins()
{
    config.igate_en = true;
    config.tx_timeslot = 2000;
    const Configuration start = beforeTrial = config;
    for (const AtSource source : {AtSource::Serial, AtSource::Bluetooth, AtSource::Mqtt, AtSource::Message})
    {
        const bool owner = source != AtSource::Message;
        trialRuns = true;
        config.tx_timeslot = 9;
        assert(ask("TX_TIMESLOT?", source) == "9" && ask("TIME?", source) != "ERR" && trialRuns);
        assert(handleATCommand("AT+IGATE_EN=0", source) == "OK" && !config.igate_en);
        assert(trialRuns == !owner && config.tx_timeslot == (owner ? 2000 : 9));
        trialRuns = true;
        saveSucceeds = true;
        assert(handleATCommand("AT+SAVECONFIG", source) == "Configuration Saved" && trialRuns == !owner);
        trialRuns = false;
        config = start;
    }
}

static void testValues()
{
    // The value that a setting has is no change, so it would be taken.
    config.aprs_port = 14580;
    config.trk_interval = config.igate_interval = config.digi_interval = config.wx_interval = config.tlm0_data_interval = 600;
    config.i2c_freq = 400000;
    config.rf.sync = 0x12;
    config.rf.freq = 433.775F;
    const Configuration start = config;
    for (const AtSource source : {AtSource::Serial, AtSource::Bluetooth, AtSource::Mqtt, AtSource::Message})
    {
        // Alone each of these is no value for its setting, whatever the others are.
        for (const char *command : {"RF_FREQ=", "RF_FREQ=nan", "RF_FREQ=inf", "RF_FREQ=0x1B1", "RF_FREQ=433.775MHz", "RF_FREQ=433.7.5", "RF_SF=9-1", "RF_FREQ=-433", "RF_FREQ_OFFSET=-125Hz",
                                    "RF_FREQ_OFFSET=1000001", "RF_FREQ_OFFSET=-1000001", "RF_SF=4", "RF_SF=13", "RF_SF=9.5", "RF_SYNC=256", "RF_SYNC=-1",
                                    "RF_POWER=128", "APRS_PORT=0", "APRS_PORT=65536", "TRK_LAT=90.1", "TRK_LON=-180.1", "TRK_INTERVAL=0", "TRK_INTERVAL=65536",
                                    "IGATE_INTERVAL=9", "DIGI_INTERVAL=", "WX_INTERVAL=1", "TLM0_DATA_INTERVAL=0", "TIMEZONE=15", "WIFI_MODE=4", "WIFI_MODE=255",
                                    "I2C_FREQ=0", "I2C_RST_PIN=28", "GNSS_PPS_GPIO=24", "COUNTER0_GPIO=99", "IGATE_EN=2", "IGATE_EN=", "IGATE_EN=10", "CONTRAST=256"})
            refuse(command, source);
        assert(ask("RF_FREQ=433.775", source) == "OK" && config.rf.freq == 433.775F);
        assert(ask("RF_FREQ_OFFSET=+125", source) == "OK" && config.rf.freq_offset == 125);
        assert(ask("I2C_RST_PIN=-1", source) == "OK" && config.i2c_rst_pin == -1);
        assert(ask("WIFI_MODE=3", source) == "OK" && config.wifi_mode == 3);
        // A legacy file can have any signed byte. A new command must be a real option.
        config.wifi_power = -100;
        for (const char *bad : {"WIFI_POWER=-100", "WIFI_POWER=-5", "WIFI_POWER=0", "WIFI_POWER=7", "WIFI_POWER=77", "WIFI_POWER=100"})
            refuse(bad, source);
        assert(ask("WIFI_POWER=-4", source) == "OK" && config.wifi_power == -4);
        assert(ask("WIFI_POWER=8", source) == "OK" && config.wifi_power == 8);
        assert(ask("WIFI_POWER=78", source) == "OK" && config.wifi_power == 78);
#if defined(BLUETOOTH) && !defined(CONFIG_IDF_TARGET_ESP32)
        config.bt_power = 100;
        for (const char *bad : {"BT_POWER=100", "BT_POWER=-13", "BT_POWER=10", "BT_POWER=8"})
            refuse(bad, source);
        assert(ask("BT_POWER=-12", source) == "OK" && config.bt_power == -12);
        assert(ask("BT_POWER=9", source) == "OK" && config.bt_power == 9);
#endif
        // Bits that nothing uses. A sleep would wait for a query or a status for ever.
        for (const char *command : {"PWR_SLEEP_ACTIVATE=255", "PWR_SLEEP_ACTIVATE=32", "PWR_SLEEP_ACTIVATE=64", "RF2INETFILTER=2048", "RF2INETFILTER=65535", "INET2RFFILTER=32768",
                                    "INET2RFFILTER=2048", "DIGIFILTER=32768", "DISPFILTER=4096", "WIFI_AP_CH=0", "WIFI_AP_CH=14", "RF_LNA=7",
                                    "RF_FREQ= 433.775", "TX_TIMESLOT=60001", "I2C_FREQ=800001", "WIFI_AP_PASS=1234567"})
            refuse(command, source);
        assert(ask("PWR_SLEEP_ACTIVATE=159", source) == "OK" && config.pwr_sleep_activate == 159 && ask("PWR_SLEEP_ACTIVATE=0", source) == "OK");
        assert(ask("RF2INETFILTER=34815", source) == "OK" && config.rf2inetFilter == 34815 && ask("DIGIFILTER=2047", source) == "OK" && ask("DISPFILTER=0", source) == "OK");
        assert(ask("WIFI_AP_CH=1", source) == "OK" && ask("WIFI_AP_CH=13", source) == "OK" && ask("RF_LNA=0", source) == "OK" && ask("RF_LNA=6", source) == "OK");
#ifdef MQTT
        refuse("MQTT_TOPIC_FLAG=4", source);
        strcpy(config.mqtt_topic, "aprs");
        refuse("MQTT_TOPIC=", source);
        assert(!strcmp(config.mqtt_topic, "aprs"));
#endif
#ifdef BLUETOOTH
        strcpy(config.bt_name, "aprs");
        refuse("BT_NAME=", source);
        assert(!strcmp(config.bt_name, "aprs"));
#endif
#ifdef MQTT
        assert(ask("MQTT_TOPIC_FLAG=3", source) == "OK" && config.mqtt_topic_flag == 3);
#endif
#ifdef PPPOS
        refuse("PPP_MODEL=7", source);
        assert(ask("PPP_MODEL=6", source) == "OK");
#endif
        config = start;
    }
    for (const AtSource source : {AtSource::Serial, AtSource::Bluetooth, AtSource::Mqtt})
    {
        config.rf.type = RF_SX1262;
        config.rf.mode = RF_MODE_LoRa;
        config.rf.bw = 125;
        config.rf.freq = 433.775F;
        config.rf.freq_offset = 0;
        config.rf.power = 10;
        // There is no such width, power or frequency with this chip.
        for (const char *command : {"RF_BW=11", "RF_BW=125.5", "RF_BW=0", "RF_POWER=23", "RF_POWER=-10", "RF_FREQ=2400", "RF_MODE=5"})
            refuse(command, source);
        assert(ask("RF_BW=10.4", source) == "OK" && ask("RF_BW=125", source) == "OK" && ask("RF_POWER=22", source) == "OK");
        // Another mode needs another width, and then the way is free.
        assert(ask("RF_MODE=2", source) == "OK" && config.rf.bw == 125);
        refuse("RF_BW=250", source);
        assert(ask("RF_BW=11.7", source) == "OK");
        assert(ask("RF_TYPE=11", source) == "OK" && ask("RF_MODE=1", source) == "OK");
        refuse("RF_FREQ=434", source);
        assert(ask("RF_FREQ=2440", source) == "OK" && ask("RF_BW=812.5", source) == "OK");

        // A script can restore the exact bandwidth that it read, on either radio.
        const auto roundTrip = [&](const std::string &key, RadioConfig &radio) {
            assert(ask((key + "=203.125").c_str(), source) == "OK");
            const std::string saved = ask((key + "?").c_str(), source);
            assert(saved == "203.125");
            assert(ask((key + "=406.25").c_str(), source) == "OK");
            assert(ask((key + "?").c_str(), source) == "406.25");
            assert(ask((key + "=" + saved).c_str(), source) == "OK" && radio.bw == 203.125f);
        };
        roundTrip("RF_BW", config.rf);
#ifdef RF2
        config.rf1.type = RF_SX1280;
        config.rf1.mode = RF_MODE_LoRa;
        roundTrip("RF1_BW", config.rf1);
#endif

        // Outside of the radio no command may spoil another setting.
        config.trk_gps = config.trk_smartbeacon = true;
        config.trk_interval = 0; // from an old file, and not in use
        refuse("TRK_SMARTBEACON=0", source);
        refuse("TRK_GPS=0", source);
        assert(ask("TRK_INTERVAL=60", source) == "OK" && ask("TRK_SMARTBEACON=0", source) == "OK");
        std::strcpy(config.trk_mycall, "N0CALL");
        assert(ask("TRK_SSID=15", source) == "OK");
        refuse("TRK_MYCALL=N0CALLA", source);
        assert(ask("TRK_SSID=9", source) == "OK" && ask("TRK_MYCALL=N0CALLA", source) == "OK");
        refuse("TRK_SSID=10", source);
        config = start;
    }
    // A message may have several commands, and they are checked together.
    config.trk_gps = config.trk_smartbeacon = true;
    config.trk_interval = 0;
    assert(ask("TRK_SMARTBEACON=0", AtSource::Message) == "OK" && ask("TRK_INTERVAL=60", AtSource::Message) == "OK");
    config = start;
}

// Settings that never did anything are gone, their commands are not.
static void testUnusedSettings()
{
    for (const char *name : {"TITLE", "MODEM", "TRK_SAT", "TRK_DX"})
    {
        const String prefix = String("AT+") + name;
        expect(prefix + "=1", "OK");
        expect(prefix + "=0", "OK");
        expect(prefix + "?", "0");
        expect(prefix + "=2", handleATCommand("AT+NO_SUCH_COMMAND", AtSource::Serial).c_str());
    }
    // These two promised more than a switch, so nobody is told OK any more.
    for (const char *command : {"AT+WX_TLM_INTERVAL=7", "AT+WX_TLM_INTERVAL?", "AT+IGATE_MONICALL=\"N0CALL-1\"", "AT+IGATE_MONICALL?"})
    {
        expect(command, "ERR: this setting is gone");
        assert(handleATCommand(command, AtSource::Message) == "ERR"); // Else the run would go on.
    }
    expect("AT+WX_TLM_INTERVALS?", "ERR");
    expect("AT+IGATE_MONICALL", "ERR");
}

static void testEditFailure()
{
    fw::settings::editAvailable = false;
    saveSucceeds = true;
    const Configuration before = config;
    expect("AT+RF_FREQ=432", "ERR");
    expect("AT+RF_FREQ?", "ERR");
    expect("AT+SYNCTIME=1", "ERR");
    expect("AT+SYNCTIME?", "ERR");
    expect("AT+WIFI?", "ERR");
    expect("AT+MODE?", "ERR");
    expect("AT+TIME=2026-12-20 12:34:56", "ERR");
    expect("AT", "OK");
    expect("AT+WIFI_STATUS?", "WiFi Status: Connected");
    expect("AT+SAVECONFIG", "Failed to Save Configuration");
    assert(config.rf.freq == before.rf.freq && config.synctime == before.synctime);
    assert(config.wifi_mode == before.wifi_mode && config.timeZone == before.timeZone);
    fw::settings::editAvailable = true;
}

#ifdef LOG_FILE
// Whatever the transport carries, the reply is whole lines, and the first one
// tells how many rows are in it.
static void testReplyLimit()
{
    using namespace fw::storage;
    logStore().clear();
    const std::string header = std::string(300, 'h') + "\r\n";
    const char *rows[] = {"2026-01,a\r\n", "2026-02,b\r\n", "2026-03,c\r\n"};
    for (const char *row : rows)
        assert(logStore().push(LogKind::Weather, header.data(), header.size(), row, strlen(row), 0) ==
               LogStore::Result::Stored);
    const auto read = [](size_t limit) {
        const String reply = handleATCommand("AT+LOGREAD=wx,3", AtSource::Mqtt, limit);
        assert(reply.length() <= limit || reply == "ERR");
        return std::string(reply.c_str());
    };
    const std::string all = "2026-01,a\r\n2026-02,b\r\n2026-03,c";
    const size_t whole = 10 + header.size() + all.size();
    assert(read(whole) == "ROWS:3/3\r\n" + header + all);
    assert(read(whole - 1) == "ROWS:2/3\r\n" + header + all.substr(11));
    // One BLE notification: the header alone would leave no row.
    assert(read(252) == "ROWS:3/3,NOHEADER\r\n" + all);
    assert(read(19 + 9) == "ROWS:1/3,NOHEADER\r\n2026-03,c");
    assert(read(19 + 8) == "ROWS:0/3" && read(9) == "ROWS:0/3");
    assert(read(8) == "ERR" && read(0) == "ERR"); // An APRS message has no room.
    for (size_t limit = 0; limit < whole + 5; ++limit)
        read(limit);
}

static void testRamLog()
{
    using namespace fw::storage;
    // The readers work while a settings edit holds the lock.
    fw::settings::editAvailable = false;
    expect("AT+LOGSTAT?", "SIZE:0,USED:0,TRK:0,IGATE:0,DIGI:0,WX:0,EVICTED:0,REJECTED:0,NOMEM:0");
    expect("AT+LOGREAD=trk,5", "EMPTY");
    const auto push = [](LogKind kind, const char *header, const std::string &row) {
        assert(logStore().push(kind, header, strlen(header), row.data(), row.size(), 0) ==
               LogStore::Result::Stored);
    };
    for (const char *row : {"1,a\r\n", "2,b\r\n", "3,c\r\n"})
        push(LogKind::Tracker, "head\r\n", row);
    push(LogKind::Weather, "wx\r\n", "9\r\n");
    expect("AT+LOGREAD=trk,2", "ROWS:2/2\r\nhead\r\n2,b\r\n3,c");
    expect("AT+LOGREAD=trk,999999", "ROWS:3/3\r\nhead\r\n1,a\r\n2,b\r\n3,c");
    expect("AT+LOGREAD=wx,1", "ROWS:1/1\r\nwx\r\n9");
    for (const char *bad : {"AT+LOGREAD=trk", "AT+LOGREAD=trk,", "AT+LOGREAD=trk,0", "AT+LOGREAD=trk,-1",
                            "AT+LOGREAD=trk,2x", "AT+LOGREAD=tr,2", "AT+LOGREAD=,2", "AT+LOGREAD=trkx,2"})
        expect(bad, "ERR");

    // Long rows: the newest that fit 2 KiB, whole.
    for (char fill = 'a'; fill < 'k'; ++fill)
        push(LogKind::Weather, "wx\r\n", std::string(500, fill) + "\r\n");
    const String reply = handleATCommand("AT+LOGREAD=wx,20", AtSource::Serial);
    assert(reply.length() == 11 + 4 + 4 * 502 - 2 && reply.startsWith("ROWS:4/11\r\nwx\r\ngggg") &&
           reply.endsWith("jjj"));
    testReplyLimit();
    assert(handleATCommand("AT+LOGSTAT?", AtSource::Message).startsWith("SIZE:65536,"));
    fw::settings::editAvailable = true;
}
#endif

static void testFeatureCommands()
{
#ifdef BLUETOOTH
    setting("AT+BT_MODE", "2", "2", config.bt_mode, 2);
    setting("AT+BT_MODE", "3", "3", config.bt_mode, 3); // AT commands
#if !defined(CONFIG_IDF_TARGET_ESP32)
    expect("AT+BT_UUID?", "");
#else
    expect("AT+BT_UUID?", "ERR");
#endif
#else
    expect("AT+BT_MODE?", "ERR");
    expect("AT+BT_UUID?", "ERR");
#endif
#ifdef PPPOS
    setting("AT+PPP_ENABLE", "1", "1", config.ppp_enable, true);
#else
    expect("AT+PPP_ENABLE?", "ERR");
#endif
#ifdef MQTT
    setting("AT+MQTT_PORT", "1883", "1883", config.mqtt_port, 1883);
#else
    expect("AT+MQTT_PORT?", "ERR");
#endif
#ifdef LOG_FILE
    setting("AT+LOG", "0", "0", config.log, 0);
    setting("AT+LOG", "33", "33", config.log, 33); // Tracker rows, also to flash.
    testRamLog();
#else
    expect("AT+LOG?", "ERR");
#endif
}

// Every query in the source, asked over each channel. Only the serial port may
// learn a password, PIN or private key, and it learns all of them.
static void testSecrets()
{
    static const char *const queries[] = {
#include "queries.inc"
    };
    const auto mark = [](auto &field, const char *name) {
        snprintf(field, sizeof(field), "%s", name);
    };
    const char *const stations[] = {"SECRET-0", "SECRET-1", "SECRET-2", "SECRET-3", "SECRET-4"};
    for (int i = 0; i < 5; ++i)
        mark(config.wifi_sta[i].wifi_pass, stations[i]);
    mark(config.wifi_ap_pass, "SECRET-AP");
    mark(config.wg_private_key, "SECRET-VPN");
    mark(config.http_password, "SECRET-WEB");
    mark(config.msg_key, "SECRET-MSG");
    unsigned secrets = 8; // No command reads msg_key; it is set to be found if one ever does.
#ifdef BLUETOOTH
    config.bt_pin = 730919;
    secrets++;
#endif
#ifdef PPPOS
    mark(config.ppp_pin, "SECRET-");
    secrets++;
#endif
#ifdef MQTT
    mark(config.mqtt_pass, "SECRET-MQTT");
    secrets++;
#endif
    const auto leaks = [](const String &reply) {
        return reply.indexOf("SECRET-") >= 0 || reply.indexOf("730919") >= 0;
    };
    for (const AtSource source : {AtSource::Serial, AtSource::Bluetooth, AtSource::Mqtt, AtSource::Message})
    {
        unsigned told = 0, hidden = 0;
        const unsigned edits = fw::settings::editAcquisitions;
        for (const char *query : queries)
        {
            const String reply = handleATCommand(query, source);
            told += leaks(reply);
            hidden += reply == "***";
        }
        assert(fw::settings::editAcquisitions == edits);
        assert(told == (source == AtSource::Serial ? secrets : 0));
        assert(hidden == (source == AtSource::Serial ? 0 : secrets));
    }
    // Setting one still works from every channel, and an empty one looks the same.
    assert(handleATCommand("AT+WIFI_AP_PASS=\"\"", AtSource::Mqtt) == "OK" && !*config.wifi_ap_pass);
    assert(handleATCommand("AT+WIFI_AP_PASS?", AtSource::Mqtt) == "***");
    assert(handleATCommand("AT+HTTP_PASSWORD=\"\"", AtSource::Serial) == "ERR");
}

// No channel for commands decides which ones run from messages, not even to switch them off.
static void testMessageCommandMode()
{
    for (const AtSource source : {AtSource::Serial, AtSource::Bluetooth, AtSource::Mqtt, AtSource::Message})
    {
        for (const fw::CommandMode mode : {fw::CommandMode::Off, fw::CommandMode::Signed, fw::CommandMode::Insecure})
        {
            config.message_commands = mode;
            for (const char *command : {"AT+AT_CMD_MSG=0", "AT+AT_CMD_MSG=1", "AT+AT_CMD_MSG=2", "AT+AT_CMD_MSG=insecure"})
                assert(handleATCommand(command, source) == "ERR" && config.message_commands == mode);
            assert(handleATCommand("AT+AT_CMD_MSG?", source) == String(static_cast<int>(mode)));
        }
    }
}

int main()
{
    testRadio();
    testDispatch();
    testFeatureCommands();
    testSecrets();
    testMessageCommandMode();
    testRadioStatus();
    testTexts();
    testOwnerWins();
    testValues();
    testUnusedSettings();
    testEditFailure();
    printf("AT dispatch passed: %u commands\n", checks);
}
