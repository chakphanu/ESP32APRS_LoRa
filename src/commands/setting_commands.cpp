#include "core/chip.h"
#include "core/features.h"
#include "core/table.h"
#include "setting_commands.h"

#include "aprs/packet_type.h"
#include "config/groups.h"
#include "config/wiring.h"
#include "settings/groups.h"
#include "settings/pins.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>

namespace fw::at {
namespace {

using settings::Store;

enum class Is : uint8_t { Plain, Secret, Pin, WifiMode, WifiChannel, WifiPower, BlePower, Lna, Bandwidth, Modem, Filter, UplinkFilter, Waits, Topics, Wiring };

struct Setting
{
    const char *key;
    Store store;
    uint16_t offset, size; // in the configuration, or in the settings of a radio
    Is is;
    uint8_t digits; // after the point, in an answer
};

template <typename T> constexpr Setting setting(const char *name, size_t offset, Is is, uint8_t digits = 6)
{
    return {name, settings::StoreOf<T>::value, static_cast<uint16_t>(offset), sizeof(T), is, digits};
}

template <typename T> constexpr Setting radioSetting(const char *name, size_t offset, uint8_t digits = 6, Is is = Is::Plain)
{
    return setting<T>(name, offset, is, digits);
}

#define ROW(name, member, is) setting<decltype(Configuration::member)>(name, offsetof(Configuration, member), is)
#define SETTING(name, member) ROW(name, member, Is::Plain)
#define SECRET(name, member) ROW(name, member, Is::Secret)
#define PIN(name, member) ROW(name, member, Is::Pin)
#define RADIO(name, member, ...) radioSetting<decltype(RadioConfig::member)>(name, offsetof(RadioConfig, member), ##__VA_ARGS__)
#define RADIO_PIN(name, member) setting<decltype(RadioConfig::member)>(name, offsetof(RadioConfig, member), Is::Pin)

// After "RF_", and "RF1_" for the second radio. PREAMABLE is the spelling on the wire.
constexpr Setting radio[] = {
    RADIO("EN", en),
    RADIO("TYPE", type),
    RADIO("MODE", mode),
    RADIO("FREQ", freq, 5),
    RADIO("FREQ_OFFSET", freq_offset),
    RADIO("BW", bw, 3, Is::Bandwidth),
    RADIO("BR", br, 2),
    RADIO("SF", sf),
    RADIO("CR", cr),
    RADIO("SYNC", sync),
    RADIO("POWER", power),
    RADIO("PREAMABLE", preamble),
    RADIO("LNA", lna, 0, Is::Lna),
    RADIO("AX25", ax25),
    RADIO("SHAPING", shaping),
    RADIO("ENCODING", encoding),
    RADIO("RX_BOOST", rx_boost),
    RADIO("CAD", cad),
    RADIO_PIN("TX_GPIO", tx_gpio),
    RADIO_PIN("RX_GPIO", rx_gpio),
    RADIO_PIN("DIO1_GPIO", dio1_gpio),
    RADIO_PIN("RESET_GPIO", reset_gpio),
    RADIO_PIN("DIO0_GPIO", dio0_gpio),
    RADIO_PIN("DIO2_GPIO", dio2_gpio),
    RADIO_PIN("NSS_GPIO", nss_gpio),
    RADIO_PIN("SCLK_GPIO", sclk_gpio),
    RADIO_PIN("MISO_GPIO", miso_gpio),
    RADIO_PIN("MOSI_GPIO", mosi_gpio),
    RADIO("TX_ACTIVE", tx_active),
    RADIO("RX_ACTIVE", rx_active),
    RADIO("RESET_ACTIVE", reset_active),
    RADIO("NSS_ACTIVE", nss_active),
};

constexpr Setting allOthers[] = {
    SETTING("TIMEZONE", timeZone),
    SETTING("SYNCTIME", synctime),
    ROW("WIFI_MODE", wifi_mode, Is::WifiMode),
    ROW("WIFI_POWER", wifi_power, Is::WifiPower),
    SETTING("WIFI0EN", wifi_sta[0].enable),
    SETTING("WIFI0SSID", wifi_sta[0].wifi_ssid),
    SECRET("WIFI0PASS", wifi_sta[0].wifi_pass),
    SETTING("WIFI1EN", wifi_sta[1].enable),
    SETTING("WIFI1SSID", wifi_sta[1].wifi_ssid),
    SECRET("WIFI1PASS", wifi_sta[1].wifi_pass),
    SETTING("WIFI2EN", wifi_sta[2].enable),
    SETTING("WIFI2SSID", wifi_sta[2].wifi_ssid),
    SECRET("WIFI2PASS", wifi_sta[2].wifi_pass),
    SETTING("WIFI3EN", wifi_sta[3].enable),
    SETTING("WIFI3SSID", wifi_sta[3].wifi_ssid),
    SECRET("WIFI3PASS", wifi_sta[3].wifi_pass),
    SETTING("WIFI4EN", wifi_sta[4].enable),
    SETTING("WIFI4SSID", wifi_sta[4].wifi_ssid),
    SECRET("WIFI4PASS", wifi_sta[4].wifi_pass),
    ROW("WIFI_AP_CH", wifi_ap_ch, Is::WifiChannel),
    SETTING("WIFI_AP_SSID", wifi_ap_ssid),
    SECRET("WIFI_AP_PASS", wifi_ap_pass),
    fw::table::from<Setting>(fw::feature::bluetooth),
    SETTING("BT_SLAVE", bt_slave),
    SETTING("BT_MASTER", bt_master),
    SETTING("BT_MODE", bt_mode),
    SETTING("BT_NAME", bt_name),
    SECRET("BT_PIN", bt_pin),
    ROW("BT_POWER", bt_power, Is::BlePower),
    fw::table::from<Setting>(fw::feature::bluetooth && !fw::chip::esp32),
    SETTING("BT_UUID", bt_uuid),
    SETTING("BT_UUID_RX", bt_uuid_rx),
    SETTING("BT_UUID_TX", bt_uuid_tx),
    fw::table::from<Setting>(true),
    SETTING("IGATE_EN", igate_en),
    SETTING("RF2INET", rf2inet),
    SETTING("INET2RF", inet2rf),
    SETTING("IGATE_LOC2RF", igate_loc2rf),
    SETTING("IGATE_LOC2INET", igate_loc2inet),
    ROW("RF2INETFILTER", rf2inetFilter, Is::UplinkFilter),
    ROW("INET2RFFILTER", inet2rfFilter, Is::Filter),
    SETTING("IGATE_SSID", igate_ssid),
    SETTING("APRS_PORT", aprs_port),
    SETTING("IGATE_MYCALL", igate_mycall),
    SETTING("IGATE_HOST", igate_host),
    SETTING("IGATE_FILTER", igate_filter),
    SETTING("IGATE_BCN", igate_bcn),
    SETTING("IGATE_GPS", igate_gps),
    SETTING("IGATE_TIMESTAMP", igate_timestamp),
    SETTING("IGATE_LAT", igate_lat),
    SETTING("IGATE_LON", igate_lon),
    SETTING("IGATE_ALT", igate_alt),
    SETTING("IGATE_INTERVAL", igate_interval),
    SETTING("IGATE_SYMBOL", igate_symbol),
    SETTING("IGATE_OBJECT", igate_object),
    SETTING("IGATE_PHG", igate_phg),
    SETTING("IGATE_PATH", igate_path),
    SETTING("IGATE_COMMENT", igate_comment),
    SETTING("IGATE_STS_INTERVAL", igate_sts_interval),
    SETTING("IGATE_STATUS", igate_status),
    SETTING("DIGI_EN", digi_en),
    SETTING("DIGI_AUTO", digi_auto),
    SETTING("DIGI_LOC2RF", digi_loc2rf),
    SETTING("DIGI_LOC2INET", digi_loc2inet),
    SETTING("DIGI_TIMESTAMP", digi_timestamp),
    SETTING("DIGI_SSID", digi_ssid),
    SETTING("DIGI_MYCALL", digi_mycall),
    SETTING("DIGI_PATH", digi_path),
    SETTING("DIGI_DELAY", digi_delay),
    ROW("DIGIFILTER", digiFilter, Is::Filter),
    SETTING("DIGI_BCN", digi_bcn),
    SETTING("DIGI_GPS", digi_gps),
    SETTING("DIGI_LAT", digi_lat),
    SETTING("DIGI_LON", digi_lon),
    SETTING("DIGI_ALT", digi_alt),
    SETTING("DIGI_INTERVAL", digi_interval),
    SETTING("DIGI_SYMBOL", digi_symbol),
    SETTING("DIGI_PHG", digi_phg),
    SETTING("DIGI_COMMENT", digi_comment),
    SETTING("DIGI_STS_INTERVAL", digi_sts_interval),
    SETTING("DIGI_STATUS", digi_status),
    SETTING("TRK_EN", trk_en),
    SETTING("TRK_LOC2RF", trk_loc2rf),
    SETTING("TRK_LOC2INET", trk_loc2inet),
    SETTING("TRK_TIMESTAMP", trk_timestamp),
    SETTING("TRK_SSID", trk_ssid),
    SETTING("TRK_MYCALL", trk_mycall),
    SETTING("TRK_PATH", trk_path),
    SETTING("TRK_GPS", trk_gps),
    SETTING("TRK_LAT", trk_lat),
    SETTING("TRK_LON", trk_lon),
    SETTING("TRK_ALT", trk_alt),
    SETTING("TRK_INTERVAL", trk_interval),
    SETTING("TRK_SMARTBEACON", trk_smartbeacon),
    SETTING("TRK_COMPRESS", trk_compress),
    SETTING("TRK_ALTITUDE", trk_altitude),
    SETTING("TRK_LOG", trk_log),
    SETTING("TRK_RSSI", trk_rssi),
    SETTING("TRK_HSPEED", trk_hspeed),
    SETTING("TRK_LSPEED", trk_lspeed),
    SETTING("TRK_MAXINTERVAL", trk_maxinterval),
    SETTING("TRK_MININTERVAL", trk_mininterval),
    SETTING("TRK_MINANGLE", trk_minangle),
    SETTING("TRK_SLOWINTERVAL", trk_slowinterval),
    SETTING("TRK_SYMBOL", trk_symbol),
    SETTING("TRK_SYMMOVE", trk_symmove),
    SETTING("TRK_SYMSTOP", trk_symstop),
    SETTING("TRK_COMMENT", trk_comment),
    SETTING("TRK_ITEM", trk_item),
    SETTING("TRK_STS_INTERVAL", trk_sts_interval),
    SETTING("TRK_STATUS", trk_status),
    SETTING("WX_EN", wx_en),
    SETTING("WX_2RF", wx_2rf),
    SETTING("WX_2INET", wx_2inet),
    SETTING("WX_TIMESTAMP", wx_timestamp),
    SETTING("WX_SSID", wx_ssid),
    SETTING("WX_MYCALL", wx_mycall),
    SETTING("WX_PATH", wx_path),
    SETTING("WX_GPS", wx_gps),
    SETTING("WX_LAT", wx_lat),
    SETTING("WX_LON", wx_lon),
    SETTING("WX_ALT", wx_alt),
    SETTING("WX_INTERVAL", wx_interval),
    SETTING("WX_FLAGE", wx_flage),
    SETTING("WX_OBJECT", wx_object),
    SETTING("WX_COMMENT", wx_comment),
    SETTING("TLM0_EN", tlm0_en),
    SETTING("TLM0_2RF", tlm0_2rf),
    SETTING("TLM0_2INET", tlm0_2inet),
    SETTING("TLM0_SSID", tlm0_ssid),
    SETTING("TLM0_MYCALL", tlm0_mycall),
    SETTING("TLM0_PATH", tlm0_path),
    SETTING("TLM0_DATA_INTERVAL", tlm0_data_interval),
    SETTING("TLM0_INFO_INTERVAL", tlm0_info_interval),
    SETTING("TLM0_BITS_ACTIVE", tlm0_BITS_Active),
    SETTING("TLM0_COMMENT", tlm0_comment),
    SETTING("OLED_ENABLE", oled_enable),
    SETTING("OLED_TIMEOUT", oled_timeout),
    SETTING("DIM", dim),
    SETTING("CONTRAST", contrast),
    SETTING("STARTUP", startup),
    SETTING("H_UP", h_up),
    SETTING("TX_DISPLAY", tx_display),
    SETTING("RX_DISPLAY", rx_display),
    ROW("DISPFILTER", dispFilter, Is::Filter),
    SETTING("DISPRF", dispRF),
    SETTING("DISPINET", dispINET),
    SETTING("TX_TIMESLOT", tx_timeslot),
    SETTING("NTP_HOST", ntp_host),
    SETTING("VPN", vpn),
    SETTING("WG_PORT", wg_port),
    SETTING("WG_PEER_ADDRESS", wg_peer_address),
    SETTING("WG_LOCAL_ADDRESS", wg_local_address),
    SETTING("WG_NETMASK_ADDRESS", wg_netmask_address),
    SETTING("WG_GW_ADDRESS", wg_gw_address),
    SETTING("WG_PUBLIC_KEY", wg_public_key),
    SECRET("WG_PRIVATE_KEY", wg_private_key),
    SETTING("HTTP_USERNAME", http_username),
    SECRET("HTTP_PASSWORD", http_password),
    SETTING("GNSS_ENABLE", gnss_enable),
    PIN("GNSS_PPS_GPIO", gnss_pps_gpio),
    SETTING("GNSS_CHANNEL", gnss_channel),
    SETTING("GNSS_TCP_PORT", gnss_tcp_port),
    SETTING("GNSS_TCP_HOST", gnss_tcp_host),
    SETTING("GNSS_AT_COMMAND", gnss_at_command),
    SETTING("I2C_ENABLE", i2c_enable),
    PIN("I2C_SDA_PIN", i2c_sda_pin),
    PIN("I2C_SCK_PIN", i2c_sck_pin),
    PIN("I2C_RST_PIN", i2c_rst_pin),
    SETTING("I2C_FREQ", i2c_freq),
    SETTING("I2C1_ENABLE", i2c1_enable),
    PIN("I2C1_SDA_PIN", i2c1_sda_pin),
    PIN("I2C1_SCK_PIN", i2c1_sck_pin),
    SETTING("I2C1_FREQ", i2c1_freq),
    SETTING("ONEWIRE_ENABLE", onewire_enable),
    PIN("ONEWIRE_GPIO", onewire_gpio),
    SETTING("UART0_ENABLE", uart0_enable),
    PIN("UART0_TX_GPIO", uart0_tx_gpio),
    PIN("UART0_RX_GPIO", uart0_rx_gpio),
    PIN("UART0_RTS_GPIO", uart0_rts_gpio),
    SETTING("UART1_ENABLE", uart1_enable),
    PIN("UART1_TX_GPIO", uart1_tx_gpio),
    PIN("UART1_RX_GPIO", uart1_rx_gpio),
    PIN("UART1_RTS_GPIO", uart1_rts_gpio),
    SETTING("UART2_ENABLE", uart2_enable),
    PIN("UART2_TX_GPIO", uart2_tx_gpio),
    PIN("UART2_RX_GPIO", uart2_rx_gpio),
    SETTING("MODBUS_ENABLE", modbus_enable),
    SETTING("MODBUS_ADDRESS", modbus_address),
    SETTING("MODBUS_CHANNEL", modbus_channel),
    PIN("MODBUS_DE_GPIO", modbus_de_gpio),
    SETTING("COUNTER0_ENABLE", counter0_enable),
    SETTING("COUNTER0_ACTIVE", counter0_active),
    PIN("COUNTER0_GPIO", counter0_gpio),
    SETTING("COUNTER1_ENABLE", counter1_enable),
    SETTING("COUNTER1_ACTIVE", counter1_active),
    PIN("COUNTER1_GPIO", counter1_gpio),
    SETTING("EXT_TNC_ENABLE", ext_tnc_enable),
    SETTING("EXT_TNC_CHANNEL", ext_tnc_channel),
    SETTING("EXT_TNC_MODE", ext_tnc_mode),
    SETTING("PWR_EN", pwr_en),
    SETTING("PWR_MODE", pwr_mode),
    SETTING("PWR_SLEEP_INTERVAL", pwr_sleep_interval),
    SETTING("PWR_STANBY_DELAY", pwr_stanby_delay),
    ROW("PWR_SLEEP_ACTIVATE", pwr_sleep_activate, Is::Waits),
    PIN("PWR_GPIO", pwr_gpio),
    SETTING("PWR_ACTIVE", pwr_active),
    ROW("CUSTOM_WIRING", custom_wiring, Is::Wiring),
    SETTING("DISP_FLIP", disp_flip),
    SETTING("DISP_BRIGHTNESS", disp_brightness),
    fw::table::from<Setting>(fw::feature::logFile),
    SETTING("LOG", log),
    fw::table::from<Setting>(fw::feature::pppos),
    SETTING("PPP_ENABLE", ppp_enable),
    SETTING("PPP_APN", ppp_apn),
    SECRET("PPP_PIN", ppp_pin),
    PIN("PPP_RST_GPIO", ppp_rst_gpio),
    PIN("PPP_TX_GPIO", ppp_tx_gpio),
    PIN("PPP_RX_GPIO", ppp_rx_gpio),
    PIN("PPP_RTS_GPIO", ppp_rts_gpio),
    PIN("PPP_CTS_GPIO", ppp_cts_gpio),
    PIN("PPP_DTR_GPIO", ppp_dtr_gpio),
    PIN("PPP_RI_GPIO", ppp_ri_gpio),
    SETTING("PPP_RST_ACTIVE", ppp_rst_active),
    SETTING("PPP_RST_DELAY", ppp_rst_delay),
    PIN("PPP_PWR_GPIO", ppp_pwr_gpio),
    SETTING("PPP_PWR_ACTIVE", ppp_pwr_active),
    SETTING("PPP_SERIAL", ppp_serial),
    ROW("PPP_MODEL", ppp_model, Is::Modem),
    SETTING("PPP_FLOW_CTRL", ppp_flow_ctrl),
    SETTING("PPP_GNSS", ppp_gnss),
    SETTING("PPP_NAPT", ppp_napt),
    fw::table::from<Setting>(fw::feature::mqtt),
    SETTING("EN_MQTT", en_mqtt),
    SETTING("MQTT_HOST", mqtt_host),
    SETTING("MQTT_TOPIC", mqtt_topic),
    SETTING("MQTT_SUBSCRIBE", mqtt_subscribe),
    SETTING("MQTT_USER", mqtt_user),
    SECRET("MQTT_PASS", mqtt_pass),
    SETTING("MQTT_PORT", mqtt_port),
    ROW("MQTT_TOPIC_FLAG", mqtt_topic_flag, Is::Topics),
    SETTING("MQTT_SUBSCRIBE_FLAG", mqtt_subscribe_flag),
    fw::table::from<Setting>(true),
    SETTING("TRK_MICE_TYPE", trk_mice_type),
    SETTING("TRK_TLM_INTERVAL", trk_tlm_interval),
    SETTING("DIGI_TLM_INTERVAL", digi_tlm_interval),
    SETTING("IGATE_TLM_INTERVAL", igate_tlm_interval),
    SETTING("HOST_NAME", host_name),
    SETTING("RESET_TIMEOUT", reset_timeout),
    SETTING("AT_CMD_MQTT", at_cmd_mqtt),
    SETTING("AT_CMD_BLUETOOTH", at_cmd_bluetooth),
    SETTING("AT_CMD_UART", at_cmd_uart),
};
constexpr auto others = fw::table::kept<allOthers>();

#undef ROW
#undef SETTING
#undef SECRET
#undef PIN
#undef RADIO
#undef RADIO_PIN

template <typename Table> const Setting *find(const Table &table, std::string_view name)
{
    for (const Setting &setting : table)
        if (name == setting.key)
            return &setting;
    return nullptr;
}

// Takes the prefix away if the name has it.
bool skip(std::string_view &name, std::string_view prefix)
{
    if (name.substr(0, prefix.size()) != prefix)
        return false;
    name.remove_prefix(prefix.size());
    return true;
}

struct Target
{
    const Setting *setting;
    size_t base; // of the radio
};

Target targetOf(std::string_view name)
{
    if (const Setting *const found = find(others, name))
        return {found, 0};
    if (skip(name, "RF_"))
        return {find(radio, name), offsetof(Configuration, rf)};
    if (fw::feature::rf2 && skip(name, "RF1_"))
        return {find(radio, name), offsetof(Configuration, rf1)};
    return {nullptr, 0};
}

char *memberOf(const Target &target, Configuration &config)
{
    return reinterpret_cast<char *>(&config) + target.base + target.setting->offset;
}

String read(const Setting &setting, const char *at)
{
    switch (setting.store)
    {
    case Store::Bool: return *reinterpret_cast<const bool *>(at) ? "1" : "0";
    case Store::U8: return String(*reinterpret_cast<const uint8_t *>(at));
    case Store::I8: return String(*reinterpret_cast<const int8_t *>(at));
    case Store::U16: return String(*reinterpret_cast<const uint16_t *>(at));
    case Store::I32: return String(*reinterpret_cast<const int32_t *>(at));
    case Store::U32: return String(*reinterpret_cast<const uint32_t *>(at));
    case Store::F32:
    {
        String text(*reinterpret_cast<const float *>(at), static_cast<unsigned>(setting.digits));
        // Keep two decimals for existing scripts, and the third when needed for widths like 203.125 kHz.
        if (setting.is == Is::Bandwidth && text.endsWith("0"))
            text.remove(text.length() - 1);
        return text;
    }
    case Store::Chars: break;
    }
    return String(at);
}

// Decimal digits only. strtod() would also take "nan" and "0x10".
bool toNumber(const char *text, double &number)
{
    char *end;
    number = std::strtod(text, &end);
    return end != text && !*end && std::strspn(text, "+-.0123456789") == std::strlen(text);
}

template <typename T> bool writeInteger(char *at, double number)
{
    if (!(number >= std::numeric_limits<T>::min() && number <= std::numeric_limits<T>::max()) || number != std::floor(number))
        return false;
    *reinterpret_cast<T *>(at) = static_cast<T>(number);
    return true;
}

// One pair of quotes around the whole value goes. Another quote belongs to the value.
bool writeText(char *at, const Setting &setting, const char *value)
{
    size_t length = std::strlen(value);
    if (length >= 2 && *value == '"' && value[length - 1] == '"')
    {
        ++value;
        length -= 2;
    }
    // takeForm trims hosts that fit. Longer inputs need the same rule before copying.
    const size_t size = setting.size;
    if (length >= size && settings::isHostField(setting.offset))
        settings::trimHost(value, length);
    if (length >= size)
        return false;
    std::memcpy(at, value, length);
    std::memset(at + length, 0, size - length); // The display reads both characters of a symbol.
    return true;
}

// False if the value does not fit the type.
bool write(const Setting &setting, char *at, const char *value)
{
    double number = 0;
    if (setting.store != Store::Chars && !toNumber(value, number))
        return false;
    switch (setting.store)
    {
    case Store::Bool:
        *reinterpret_cast<bool *>(at) = *value == '1';
        return !value[1] && (*value == '0' || *value == '1');
    case Store::U8: return writeInteger<uint8_t>(at, number);
    case Store::I8: return writeInteger<int8_t>(at, number);
    case Store::U16: return writeInteger<uint16_t>(at, number);
    case Store::I32: return writeInteger<int32_t>(at, number);
    case Store::U32: return writeInteger<uint32_t>(at, number);
    case Store::F32: *reinterpret_cast<float *>(at) = static_cast<float>(number); return true;
    case Store::Chars: break;
    }
    return writeText(at, setting, value);
}

// What no page checks, because the page does not have the setting or shows only a part of it.
bool possible(const Setting &setting, const char *at)
{
    const uint8_t byte = *reinterpret_cast<const uint8_t *>(at);
    const auto onlyBits = [&](unsigned known) { return !(*reinterpret_cast<const uint16_t *>(at) & ~known); };
    switch (setting.is)
    {
    case Is::Plain:
    case Is::Bandwidth:
    case Is::Wiring:
    case Is::Secret: return true;
    case Is::Pin:
    {
        const int pin = *reinterpret_cast<const int8_t *>(at);
        return pin == -1 || (pin >= 0 && settings::usablePin(pin));
    }
    case Is::WifiPower:
    {
        const auto power = *reinterpret_cast<const int8_t *>(at);
        // AT still accepts the documented legacy -1 dBm setting.
        return power == -4 || settings::wifiPowerOptions.contains(power);
    }
    case Is::BlePower:
        if constexpr (fw::feature::bluetooth && !fw::chip::esp32)
            return settings::blePowerOptions.contains(*reinterpret_cast<const int8_t *>(at));
        return true; // Classic Bluetooth has no BLE power control.
    case Is::WifiMode: return byte <= WIFI_AP_STA_FIX;
    case Is::WifiChannel: return byte >= 1 && byte <= 13;
    case Is::Lna: return byte <= 6; // SX127x: 0 is automatic, 1 the highest gain
    case Is::Modem: return byte <= 6; // ppp_modem_model_t, up to the SIM800
    case Is::Filter: return onlyBits(FILTER_KINDS);
    case Is::UplinkFilter: return onlyBits(FILTER_KINDS | FILTER_ENABLE_ALL);
    case Is::Waits: return !(byte & ~ACTIVATE_WAITS);
    case Is::Topics: return onlyBits(MQTT_TOPIC_ALL);
    }
    return false;
}

// The rules of the web pages for the values together. A change of the chip or the mode of
// a radio may leave its other values wrong, because each command changes one of them: no
// order of the commands would be right otherwise. The radio stays off until all fit.
bool fits(const Setting &setting, const Configuration &before, const Configuration &now)
{
    struct Search
    {
        const Setting &setting;
        bool refused;
    } search{setting, false};
    settings::checkChange(before, now, [](const settings::Refused &refused, void *context) {
        auto &search = *static_cast<Search *>(context);
        if (&refused.in.group != &settings::radioGroup || refused.field.offset == search.setting.offset)
            search.refused = true;
    }, &search);
    return !search.refused;
}

} // namespace

const char *radioSettingName(const char *key)
{
    const unsigned index = settings::find(settings::radioGroup, key);
    if (index < settings::radioGroup.count)
        for (const Setting &setting : radio)
            if (setting.offset == settings::radioGroup.fields[index].offset)
                return setting.key;
    return key;
}

std::optional<String> settingCommand(const Request &request, Configuration &config, AtSource source)
{
    if (request.form != Form::Query && request.form != Form::Set)
        return std::nullopt;
    const Target target = targetOf(request.name);
    if (!target.setting)
        return std::nullopt;
    const Setting &setting = *target.setting;
    char *const at = memberOf(target, config);
    if (request.form == Form::Query)
        return setting.is == Is::Secret && source != AtSource::Serial ? String("***") : read(setting, at);

    // Nobody sees the change before it is found good.
    const std::unique_ptr<Configuration> changed(new (std::nothrow) Configuration(config));
    if (!changed)
        return "ERR";
    char *const value = memberOf(target, *changed);
    if (!write(setting, value, request.value) || !possible(setting, value) || !settings::takeForm(config, *changed))
        return "ERR";
    // Of a message too: AT+CUSTOM_WIRING=1 has to come before the pins.
    if (setting.is != Is::Wiring && !config.custom_wiring && settings::wiredOtherwise(*changed))
        return "ERR";
    // The commands of a message are checked together, after the last one.
    if (source != AtSource::Message && !fits(setting, config, *changed))
        return "ERR";
    std::memcpy(at, value, setting.size);
    if (setting.is == Is::Wiring && !config.custom_wiring)
        settings::restoreWiring(config);
    return "OK";
}

} // namespace fw::at
