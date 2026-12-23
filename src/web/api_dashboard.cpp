#include "api_dashboard.h"
#include "json_object.h"
#include "storage_room.h"
#include "app/statistics.h"
#include "aprs/history.h"
#include "board/battery_state.h"
#include "board/profile.h"
#include "board/tsens.h"
#include "config.h"
#include "config/second_radio.h"
#include "config_persistence.h"
#include "network/wifi.h"
#include "sensors/fan.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <cstring>
#ifdef SDCARD
#include "storage/sd.h"
#include <SD.h>
#endif

namespace fw::web {
namespace {

#ifdef RF2
constexpr unsigned radios = 2;
#else
constexpr unsigned radios = 1;
#endif

// The settings of this answer, copied so that no lock is held afterwards. It is
// public: no name of a WiFi network, no user and no password belongs here.
struct Setup
{
    RadioConfig radio[radios];
    float timeZone;
    bool igate;
    char server[sizeof(config.igate_host) + 1];
    uint16_t port;
#ifdef BLUETOOTH
    bool bluetooth;
    uint8_t bluetoothMode;
    char bluetoothName[sizeof(config.bt_name) + 1];
#endif
};

template <size_t N, size_t M> void copyText(char (&to)[N], const char (&from)[M])
{
    static_assert(N == M + 1);
    std::memcpy(to, from, M);
    to[M] = '\0';
}

#ifdef BLUETOOTH
void copyBluetooth(Setup &out)
{
    out.bluetooth = config.bt_master;
    out.bluetoothMode = config.bt_mode;
    copyText(out.bluetoothName, config.bt_name);
}

void describeBluetooth(JsonObject &json, const Setup &setup)
{
    json.flag("bluetooth", setup.bluetooth);
    json.text("bluetooth_name", setup.bluetoothName);
    json.number("bluetooth_mode", setup.bluetoothMode);
}
#else
void copyBluetooth(Setup &) {}
void describeBluetooth(JsonObject &, const Setup &) {}
#endif

#ifdef SDCARD
void describeCardSize(JsonObject &json)
{
    if (sdCardMounted && SD.cardType() != CARD_NONE)
        json.number("sd_size", SD.cardSize());
}
#else
void describeCardSize(JsonObject &) {}
#endif

#if FW_HAS_FAN
void describeFan(JsonObject &json)
{
    const auto fan = sensor::fanSnapshot();
    json.real("fan_temperature", fan.ready, fan.temperature, 1);
    json.number("fan", fan.duty);
}
#else
void describeFan(JsonObject &) {}
#endif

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
#ifdef BOARD_HAS_PSRAM
    json.number("psram", ESP.getFreePsram());
    json.number("psram_size", ESP.getPsramSize());
#endif
    describeStorage(json, "files", "files_size");
    describeCardSize(json);
    const auto battery = board::batterySnapshot();
    if (battery.maintenanceValid)
        json.real("battery", true, battery.voltage, 2);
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
    return true;
}

} // namespace fw::web
