#include "api_dashboard.h"
#include "json_object.h"
#include "storage_room.h"
#include "app/statistics.h"
#include "aprs/history.h"
#include "board/battery_state.h"
#include "board/profile.h"
#include "board/tsens.h"
#include "config.h"
#include "core/features.h"
#include "config/second_radio.h"
#include "config_persistence.h"
#include "network/wifi.h"
#include "sensors/fan.h"
#include "storage/volume.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <rx_load.h>
#include <cstring>

namespace fw::web {
namespace {

constexpr unsigned radios = feature::radios;

// Of each part that sends. All of it goes on the air.
struct Station
{
    char call[sizeof(Configuration::igate_mycall) + 5]; // with "-" and the SSID
    char object[sizeof(Configuration::wx_object) + 1];
};

// The settings of this answer, copied so that no lock is held afterwards. It is
// public: no name of a WiFi network, no user and no password belongs here.
struct Setup
{
    RadioConfig radio[radios];
    float timeZone;
    bool igate;
    char server[sizeof(config.igate_host) + 1];
    uint16_t port;
    Station igateStation, digi, tracker, weather;
    uint16_t digiDelay, trackerInterval;
    bool trackerSmart;
    bool bluetooth;
    uint8_t bluetoothMode;
    char bluetoothName[sizeof(config.bt_name) + 1];
};

template <size_t N, size_t M> void copyText(char (&to)[N], const char (&from)[M])
{
    static_assert(N == M + 1);
    std::memcpy(to, from, M);
    to[M] = '\0';
}

// An SSID of 0 is not written, as in a packet.
template <size_t N> void copyCall(Station &out, const char (&call)[N], uint8_t ssid)
{
    static_assert(N + 5 == sizeof(out.call));
    const int length = strnlen(call, N);
    if (ssid && length)
        snprintf(out.call, sizeof(out.call), "%.*s-%u", length, call, unsigned(ssid));
    else
        snprintf(out.call, sizeof(out.call), "%.*s", length, call);
}

void copyStations(Setup &out)
{
    copyCall(out.igateStation, config.igate_mycall, config.igate_ssid);
    copyCall(out.digi, config.digi_mycall, config.digi_ssid);
    copyCall(out.tracker, config.trk_mycall, config.trk_ssid);
    copyCall(out.weather, config.wx_mycall, config.wx_ssid);
    copyText(out.tracker.object, config.trk_item);
    copyText(out.weather.object, config.wx_object);
    out.digiDelay = config.digi_delay;
    out.trackerSmart = config.trk_smartbeacon;
    out.trackerInterval = config.trk_interval;
}

void describeStations(JsonObject &json, const Setup &setup)
{
    json.text("igate_call", setup.igateStation.call);
    json.text("digi_call", setup.digi.call);
    json.number("digi_delay", setup.digiDelay);
    json.text("tracker_call", setup.tracker.call);
    json.text("tracker_object", setup.tracker.object);
    json.flag("tracker_smart", setup.trackerSmart);
    json.number("tracker_interval", setup.trackerInterval);
    json.text("wx_call", setup.weather.call);
    json.text("wx_object", setup.weather.object);
}

void copyBluetooth(Setup &out)
{
    if constexpr (feature::bluetooth)
    {
        out.bluetooth = config.bt_master;
        out.bluetoothMode = config.bt_mode;
        copyText(out.bluetoothName, config.bt_name);
    }
}

void describeBluetooth(JsonObject &json, const Setup &setup)
{
    if constexpr (feature::bluetooth)
    {
        json.flag("bluetooth", setup.bluetooth);
        json.text("bluetooth_name", setup.bluetoothName);
        json.number("bluetooth_mode", setup.bluetoothMode);
    }
}

void describeCardSize(JsonObject &json)
{
    const storage::Volume *const card = storage::cardReader();
    if (card && card->kind())
        json.number("sd_size", card->total());
}

void describeFan(JsonObject &json)
{
    if constexpr (board::hasFan)
    {
        const auto fan = sensor::fanSnapshot();
        json.real("fan_temperature", fan.ready, fan.temperature, 1);
        json.number("fan", fan.duty);
    }
}

bool copySetup(Setup &out)
{
    const settings::Read read;
    if (!read)
        return false;
    out.radio[0] = config.rf;
    if (const RadioConfig *const second = secondRadio(config))
        out.radio[radios - 1] = *second;
    out.timeZone = config.timeZone;
    out.igate = config.igate_en;
    copyText(out.server, config.igate_host);
    out.port = config.aprs_port;
    copyStations(out);
    copyBluetooth(out);
    return true;
}

void describeRadio(JsonObject &json, unsigned number, const RadioConfig &radio)
{
    json.flag("on", radio.en);
    json.number("mode", radio.mode);
    json.real("frequency", radio.freq);
    json.real("bandwidth", radio.bw);
    json.number("sf", radio.sf);
    json.number("cr", radio.cr);
    json.real("bitrate", radio.br);
    // The power of the chip, and what comes out behind a PA. Where nobody knows whether
    // there is one, the output is null.
    const board::Pa pa = board::radioDrive(number).pa;
    const board::RadioOutput output = board::radioOutput(number, radio.power, radio.pa, radio.max_power);
    json.number("power", radio.power);
    json.text("pa", paName(pa));
    json.real("output", output.known || pa == board::Pa::None, output.known ? output.dBm : radio.power, 1);
    json.flag("output_estimate", output.known);
    const bool boosted = radio.rx_boost && (radio.type == RF_SX1261 || radio.type == RF_SX1262 || radio.type == RF_SX1268 || radio.type == RF_SX126x);
    json.real("gain", radio.lna_ext + (boosted ? RF_RX_BOOST_GAIN_DB : 0));
}

} // namespace

const char *paName(board::Pa pa)
{
    switch (pa)
    {
    case board::Pa::None: return "none";
    case board::Pa::Fitted: return "fitted";
    case board::Pa::Own: return "own";
    case board::Pa::Unknown: break;
    }
    return "unknown";
}

bool describeDevice(JsonObject &json)
{
    Setup setup;
    if (!copySetup(setup))
        return false;
    // Since the start; millis() would begin again after 49.7 days.
    json.number("uptime", static_cast<long long>(esp_timer_get_time() / 1000000));
    json.number("ram", ESP.getFreeHeap());
    json.number("ram_size", ESP.getHeapSize());
    if (feature::psram)
    {
        json.number("psram", ESP.getFreePsram());
        json.number("psram_size", ESP.getPsramSize());
    }
    describeStorage(json, "files", "files_size");
    describeCardSize(json);
    const auto battery = board::batterySnapshot();
    if (battery.maintenanceValid)
    {
        json.real("battery", true, battery.voltage, 2);
        if (battery.percent >= 0)
            json.number("battery_percent", battery.percent);
    }
    json.number("cpu", ESP.getCpuFreqMHz());
    float celsius = 0;
    const bool measured = board::readChipTemperature(celsius);
    json.real("cpu_temperature", measured, celsius, 1);
    describeFan(json);
    json.real("time_zone", setup.timeZone);
    if (setup.igate)
    {
        json.text("server", setup.server);
        json.number("port", setup.port);
    }
    describeStations(json, setup);
    json.number("wifi", wifiModeEffective());
    describeBluetooth(json, setup);
    json.beginList("radios");
    unsigned number = 0;
    for (const RadioConfig &radio : setup.radio)
    {
        json.beginItem();
        describeRadio(json, ++number, radio);
        json.endItem();
    }
    json.endList();
    return true;
}

bool describeStatistics(JsonObject &json)
{
    json.number("radio_rx", status.rxCount);
    json.number("packet_rx", status.allCount);
    json.number("packet_tx", status.txCount);
    json.number("rf2inet", status.rf2inet);
    json.number("inet2rf", status.inet2rf);
    json.number("inet2rf_own", status.inet2rfOwn);
    json.number("inet2rf_not_heard", status.inet2rfNotHeard);
    json.number("inet2rf_repeated", status.inet2rfRepeated);
    json.number("digi", status.digiCount);
    json.number("drop", status.dropCount);
    json.number("error", status.errorCount);
    json.real("wifi_rssi", WiFi.isConnected(), WiFi.RSSI(), 0);
    // It changes with the list of the heard stations.
    json.number("heard", packetHistoryVersion());
    // Of each radio: the airtime received in the last hour, in ms, and the CRC errors.
    json.beginList("radios");
    for (unsigned number = 1; number <= radios; ++number)
    {
        const auto load = APRS_rxLoad(number);
        json.beginItem();
        json.real("rx_airtime", load.airtimeKnown, load.airtimeMs, 0);
        json.number("crc_errors", load.crcErrors);
        json.endItem();
    }
    json.endList();
    return true;
}

} // namespace fw::web
