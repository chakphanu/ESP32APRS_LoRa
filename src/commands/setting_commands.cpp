#include "setting_commands.h"

#include "settings/schema.h"
#include <cstdlib>
#include <cstring>

namespace fw::at {
namespace {

using settings::Store;

struct Setting
{
    const char *name;
    Store store;
    uint16_t offset, size; // in the configuration, or in the settings of a radio
    bool secret = false;
    uint8_t digits = 6; // after the point, in an answer
};

template <typename T> constexpr Setting setting(const char *name, size_t offset, bool secret = false, uint8_t digits = 6)
{
    return {name, settings::StoreOf<T>::value, static_cast<uint16_t>(offset), sizeof(T), secret, digits};
}

#define SETTING(name, member) setting<decltype(Configuration::member)>(name, offsetof(Configuration, member))
#define SECRET(name, member) setting<decltype(Configuration::member)>(name, offsetof(Configuration, member), true)
#define RADIO(name, member, ...) setting<decltype(RadioConfig::member)>(name, offsetof(RadioConfig, member), false, ##__VA_ARGS__)

// After "RF_", and "RF1_" for the second radio. PREAMABLE is the spelling on the wire.
constexpr Setting radio[] = {
    RADIO("EN", en),
    RADIO("TYPE", type),
    RADIO("MODE", mode),
    RADIO("FREQ", freq, 5),
    RADIO("FREQ_OFFSET", freq_offset),
    RADIO("BW", bw, 2),
    RADIO("BR", br, 2),
    RADIO("SF", sf),
    RADIO("CR", cr),
    RADIO("SYNC", sync),
    RADIO("POWER", power),
    RADIO("PREAMABLE", preamble),
    RADIO("LNA", lna),
    RADIO("AX25", ax25),
    RADIO("SHAPING", shaping),
    RADIO("ENCODING", encoding),
    RADIO("RX_BOOST", rx_boost),
    RADIO("CAD", cad),
    RADIO("TX_GPIO", tx_gpio),
    RADIO("RX_GPIO", rx_gpio),
    RADIO("DIO1_GPIO", dio1_gpio),
    RADIO("RESET_GPIO", reset_gpio),
    RADIO("DIO0_GPIO", dio0_gpio),
    RADIO("DIO2_GPIO", dio2_gpio),
    RADIO("NSS_GPIO", nss_gpio),
    RADIO("SCLK_GPIO", sclk_gpio),
    RADIO("MISO_GPIO", miso_gpio),
    RADIO("MOSI_GPIO", mosi_gpio),
    RADIO("TX_ACTIVE", tx_active),
    RADIO("RX_ACTIVE", rx_active),
    RADIO("RESET_ACTIVE", reset_active),
    RADIO("NSS_ACTIVE", nss_active),
};

constexpr Setting others[] = {
    SETTING("TIMEZONE", timeZone),
    SETTING("SYNCTIME", synctime),
    SETTING("WIFI_MODE", wifi_mode),
    SETTING("WIFI_POWER", wifi_power),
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
    SETTING("WIFI_AP_CH", wifi_ap_ch),
    SETTING("WIFI_AP_SSID", wifi_ap_ssid),
    SECRET("WIFI_AP_PASS", wifi_ap_pass),
#ifdef BLUETOOTH
    SETTING("BT_SLAVE", bt_slave),
    SETTING("BT_MASTER", bt_master),
    SETTING("BT_MODE", bt_mode),
    SETTING("BT_NAME", bt_name),
    SECRET("BT_PIN", bt_pin),
    SETTING("BT_POWER", bt_power),
#if !defined(CONFIG_IDF_TARGET_ESP32)
    SETTING("BT_UUID", bt_uuid),
    SETTING("BT_UUID_RX", bt_uuid_rx),
    SETTING("BT_UUID_TX", bt_uuid_tx),
#endif
#endif
    SETTING("IGATE_EN", igate_en),
    SETTING("RF2INET", rf2inet),
    SETTING("INET2RF", inet2rf),
    SETTING("IGATE_LOC2RF", igate_loc2rf),
    SETTING("IGATE_LOC2INET", igate_loc2inet),
    SETTING("RF2INETFILTER", rf2inetFilter),
    SETTING("INET2RFFILTER", inet2rfFilter),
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
    SETTING("DIGIFILTER", digiFilter),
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
    SETTING("DISPFILTER", dispFilter),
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
    SETTING("GNSS_PPS_GPIO", gnss_pps_gpio),
    SETTING("GNSS_CHANNEL", gnss_channel),
    SETTING("GNSS_TCP_PORT", gnss_tcp_port),
    SETTING("GNSS_TCP_HOST", gnss_tcp_host),
    SETTING("GNSS_AT_COMMAND", gnss_at_command),
    SETTING("I2C_ENABLE", i2c_enable),
    SETTING("I2C_SDA_PIN", i2c_sda_pin),
    SETTING("I2C_SCK_PIN", i2c_sck_pin),
    SETTING("I2C_RST_PIN", i2c_rst_pin),
    SETTING("I2C_FREQ", i2c_freq),
    SETTING("I2C1_ENABLE", i2c1_enable),
    SETTING("I2C1_SDA_PIN", i2c1_sda_pin),
    SETTING("I2C1_SCK_PIN", i2c1_sck_pin),
    SETTING("I2C1_FREQ", i2c1_freq),
    SETTING("ONEWIRE_ENABLE", onewire_enable),
    SETTING("ONEWIRE_GPIO", onewire_gpio),
    SETTING("UART0_ENABLE", uart0_enable),
    SETTING("UART0_TX_GPIO", uart0_tx_gpio),
    SETTING("UART0_RX_GPIO", uart0_rx_gpio),
    SETTING("UART0_RTS_GPIO", uart0_rts_gpio),
    SETTING("UART1_ENABLE", uart1_enable),
    SETTING("UART1_TX_GPIO", uart1_tx_gpio),
    SETTING("UART1_RX_GPIO", uart1_rx_gpio),
    SETTING("UART1_RTS_GPIO", uart1_rts_gpio),
    SETTING("UART2_ENABLE", uart2_enable),
    SETTING("UART2_TX_GPIO", uart2_tx_gpio),
    SETTING("UART2_RX_GPIO", uart2_rx_gpio),
    SETTING("MODBUS_ENABLE", modbus_enable),
    SETTING("MODBUS_ADDRESS", modbus_address),
    SETTING("MODBUS_CHANNEL", modbus_channel),
    SETTING("MODBUS_DE_GPIO", modbus_de_gpio),
    SETTING("COUNTER0_ENABLE", counter0_enable),
    SETTING("COUNTER0_ACTIVE", counter0_active),
    SETTING("COUNTER0_GPIO", counter0_gpio),
    SETTING("COUNTER1_ENABLE", counter1_enable),
    SETTING("COUNTER1_ACTIVE", counter1_active),
    SETTING("COUNTER1_GPIO", counter1_gpio),
    SETTING("EXT_TNC_ENABLE", ext_tnc_enable),
    SETTING("EXT_TNC_CHANNEL", ext_tnc_channel),
    SETTING("EXT_TNC_MODE", ext_tnc_mode),
    SETTING("PWR_EN", pwr_en),
    SETTING("PWR_MODE", pwr_mode),
    SETTING("PWR_SLEEP_INTERVAL", pwr_sleep_interval),
    SETTING("PWR_STANBY_DELAY", pwr_stanby_delay),
    SETTING("PWR_SLEEP_ACTIVATE", pwr_sleep_activate),
    SETTING("PWR_GPIO", pwr_gpio),
    SETTING("PWR_ACTIVE", pwr_active),
    SETTING("DISP_FLIP", disp_flip),
    SETTING("DISP_BRIGHTNESS", disp_brightness),
#ifdef LOG_FILE
    SETTING("LOG", log),
#endif
#ifdef PPPOS
    SETTING("PPP_ENABLE", ppp_enable),
    SETTING("PPP_APN", ppp_apn),
    SECRET("PPP_PIN", ppp_pin),
    SETTING("PPP_RST_GPIO", ppp_rst_gpio),
    SETTING("PPP_TX_GPIO", ppp_tx_gpio),
    SETTING("PPP_RX_GPIO", ppp_rx_gpio),
    SETTING("PPP_RTS_GPIO", ppp_rts_gpio),
    SETTING("PPP_CTS_GPIO", ppp_cts_gpio),
    SETTING("PPP_DTR_GPIO", ppp_dtr_gpio),
    SETTING("PPP_RI_GPIO", ppp_ri_gpio),
    SETTING("PPP_RST_ACTIVE", ppp_rst_active),
    SETTING("PPP_RST_DELAY", ppp_rst_delay),
    SETTING("PPP_PWR_GPIO", ppp_pwr_gpio),
    SETTING("PPP_PWR_ACTIVE", ppp_pwr_active),
    SETTING("PPP_SERIAL", ppp_serial),
    SETTING("PPP_MODEL", ppp_model),
    SETTING("PPP_FLOW_CTRL", ppp_flow_ctrl),
    SETTING("PPP_GNSS", ppp_gnss),
    SETTING("PPP_NAPT", ppp_napt),
#endif
#ifdef MQTT
    SETTING("EN_MQTT", en_mqtt),
    SETTING("MQTT_HOST", mqtt_host),
    SETTING("MQTT_TOPIC", mqtt_topic),
    SETTING("MQTT_SUBSCRIBE", mqtt_subscribe),
    SETTING("MQTT_USER", mqtt_user),
    SECRET("MQTT_PASS", mqtt_pass),
    SETTING("MQTT_PORT", mqtt_port),
    SETTING("MQTT_TOPIC_FLAG", mqtt_topic_flag),
    SETTING("MQTT_SUBSCRIBE_FLAG", mqtt_subscribe_flag),
#endif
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

#undef SETTING
#undef SECRET
#undef RADIO

template <size_t N> const Setting *find(const Setting (&table)[N], std::string_view name)
{
    for (const Setting &setting : table)
        if (name == setting.name)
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
    char *base;
};

Target targetOf(std::string_view name, Configuration &config)
{
    char *const base = reinterpret_cast<char *>(&config);
    if (const Setting *const found = find(others, name))
        return {found, base};
    if (skip(name, "RF_"))
        return {find(radio, name), base + offsetof(Configuration, rf)};
#ifdef RF2
    if (skip(name, "RF1_"))
        return {find(radio, name), base + offsetof(Configuration, rf1)};
#endif
    return {nullptr, base};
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
    case Store::F32: return String(*reinterpret_cast<const float *>(at), static_cast<unsigned>(setting.digits));
    case Store::Chars: break;
    }
    return String(at);
}

template <typename T> void writeInteger(char *at, const char *value) { *reinterpret_cast<T *>(at) = static_cast<T>(std::atol(value)); }

bool write(const Setting &setting, char *at, const char *value)
{
    switch (setting.store)
    {
    case Store::Bool:
        if (std::strcmp(value, "0") && std::strcmp(value, "1"))
            return false;
        *reinterpret_cast<bool *>(at) = *value == '1';
        break;
    case Store::U8: writeInteger<uint8_t>(at, value); break;
    case Store::I8: writeInteger<int8_t>(at, value); break;
    case Store::U16: writeInteger<uint16_t>(at, value); break;
    case Store::I32: writeInteger<int32_t>(at, value); break;
    case Store::U32: writeInteger<uint32_t>(at, value); break;
    case Store::F32: *reinterpret_cast<float *>(at) = static_cast<float>(std::atof(value)); break;
    case Store::Chars:
    {
        size_t used = 0;
        for (; *value && used < setting.size - 1u; ++value)
            if (*value != '"')
                at[used++] = *value;
        std::memset(at + used, 0, setting.size - used); // The display reads both characters of a symbol.
        break;
    }
    }
    return true;
}

} // namespace

std::optional<String> settingCommand(const Request &request, Configuration &config, bool tellSecrets)
{
    if (request.form != Form::Query && request.form != Form::Set)
        return std::nullopt;
    const Target target = targetOf(request.name, config);
    if (!target.setting)
        return std::nullopt;
    char *const at = target.base + target.setting->offset;
    if (request.form == Form::Query)
        return target.setting->secret && !tellSecrets ? String("***") : read(*target.setting, at);
    if (!write(*target.setting, at, request.value))
        return "ERR";
    if (target.setting->name == std::string_view("FREQ_OFFSET"))
    {
        int32_t &offset = *reinterpret_cast<int32_t *>(at);
        offset = constrain(offset, -RF_FREQ_OFFSET_MAX, RF_FREQ_OFFSET_MAX);
    }
    return "OK";
}

} // namespace fw::at
