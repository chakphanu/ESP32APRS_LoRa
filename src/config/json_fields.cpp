#include "core/chip.h"
#include "core/features.h"
#include "core/table.h"
#include "json_fields.h"

#include "commands/ble_power.h"
#include "config.h"
#include "config/second_radio.h"
#include "board/profile.h"
#include "board/radio_drive.h"
#include "config/factory_key.h"
#include "config/wiring.h"
#include "factory_intervals.h"
#include "normalize.h"
#include "settings/intervals.h"
#include "settings/pins.h"
#include "settings/schema.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace fw::settings {
namespace {

// The version of the sensor rows, see normalize.h. The first files have no such key.
constexpr const char *sensorUnitsKey = "sensorUnits", *sensorsKey = "Sensor";

// Which commands of messages run. The second one is a switch that came before the modes.
constexpr const char *commandModeKey = "cmdByMessage", *signedSwitchKey = "cmdOnMsgSigned";

enum class Form : uint8_t
{
    UnitsVersion, // always that of this firmware; read by convertOldFile()
    CommandMode, // a word; read by commandModeOf()
    Value,
    List, // of values, or of rows that lie one after the other in the list
};

// One key of the file, or one part of a row in a list.
struct Entry
{
    const char *key;
    Form form;
    Store store{};
    uint8_t count = 0;            // List: values or rows
    uint8_t parts = 0;            // List of rows: values in a row
    uint16_t offset = 0, size = 0; // Value, and the first one of a List
    uint16_t stride = 0;          // List of rows
    int16_t missing = 0;          // a number for a file without the key
    const char *text = "";        // the same for a text
    const Entry *row = nullptr;   // List of rows
    bool pin = false;             // of the chip; -1 instead of one that the memory needs
    uint8_t least = 0;            // instead of a smaller number
    bool marked = false;          // the unit of a sensor row, see unitMark
};

void doesNotFitTheTable() {} // Not constexpr, so a call ends the build.
template <typename T, typename Number> constexpr T fit(Number number)
{
    if (static_cast<Number>(static_cast<T>(number)) != number)
        doesNotFitTheTable();
    return static_cast<T>(number);
}

template <typename T> struct ValuesOf
{
    using Type = T;
    static constexpr size_t count = 1;
};
template <size_t N> struct ValuesOf<char[N]>
{
    using Type = char[N];
    static constexpr size_t count = 1;
};
template <typename T, size_t N> struct ValuesOf<T[N]>
{
    using Type = typename ValuesOf<T>::Type;
    static constexpr size_t count = N * ValuesOf<T>::count;
};

template <typename T> constexpr Entry entry(const char *key, size_t offset)
{
    using Values = ValuesOf<typename std::remove_reference<T>::type>;
    using Type = typename Values::Type;
    Entry out{key, Values::count == 1 ? Form::Value : Form::List, StoreOf<Type>::value};
    out.count = fit<uint8_t>(Values::count);
    out.offset = fit<uint16_t>(offset);
    out.size = fit<uint16_t>(sizeof(Type));
    return out;
}
template <typename T> constexpr Entry entry(const char *key, size_t offset, int missing)
{
    Entry out = entry<T>(key, offset);
    out.missing = fit<int16_t>(missing);
    return out;
}
template <typename T> constexpr Entry entry(const char *key, size_t offset, const char *missing)
{
    Entry out = entry<T>(key, offset);
    out.text = missing;
    return out;
}
constexpr Entry pin(Entry out)
{
    out.pin = true;
    return out;
}
constexpr Entry marked(Entry out)
{
    out.marked = true;
    return out;
}
constexpr Entry atLeast(int least, Entry out)
{
    out.least = fit<uint8_t>(least);
    return out;
}
template <typename Rows, size_t N> constexpr Entry rows(const char *key, size_t offset, const Entry (&row)[N])
{
    Entry out{key, Form::List};
    out.count = fit<uint8_t>(std::extent<Rows>::value);
    out.parts = fit<uint8_t>(N);
    out.offset = fit<uint16_t>(offset);
    out.stride = fit<uint16_t>(sizeof(Rows) / std::extent<Rows>::value);
    out.row = row;
    return out;
}

#define PART(type, member) entry<decltype(type::member)>(nullptr, offsetof(type, member))
#define PART_OR(type, member, missing) entry<decltype(type::member)>(nullptr, offsetof(type, member), missing)
#define SAVED(key, member) entry<decltype(Configuration::member)>(key, offsetof(Configuration, member))
#define SAVED_OR(key, member, missing) entry<decltype(Configuration::member)>(key, offsetof(Configuration, member), missing)
#define PIN(key, member) pin(SAVED(key, member))
#define ROWS(key, member, row) rows<decltype(Configuration::member)>(key, offsetof(Configuration, member), row)

constexpr Entry network[] = {
    PART(wifiSTA, enable),
    PART_OR(wifiSTA, wifi_ssid, "APRSTH"),
    PART_OR(wifiSTA, wifi_pass, "aprsthnetwork"),
};

constexpr Entry sensorRow[] = {
    PART(SensorInfo, enable), PART(SensorInfo, port), PART(SensorInfo, address),
    PART(SensorInfo, samplerate), PART(SensorInfo, averagerate),
    PART(SensorInfo, eqns[0]), PART(SensorInfo, eqns[1]), PART(SensorInfo, eqns[2]),
    PART(SensorInfo, type), PART(SensorInfo, parm), marked(PART(SensorInfo, unit)),
};
static_assert(sizeof(SensorInfo::unit) >= unitBytes + sizeof(unitMark));

// clang-format off
#define RADIO(prefix, radio)                                                                            \
    SAVED(prefix "Enable", radio.en), SAVED(prefix "Type", radio.type),                                 \
    SAVED(prefix "Freq", radio.freq), SAVED(prefix "Offset", radio.freq_offset),                        \
    SAVED(prefix "BW", radio.bw), SAVED(prefix "SF", radio.sf), SAVED(prefix "CR", radio.cr),           \
    SAVED(prefix "Sync", radio.sync), SAVED(prefix "Pwr", radio.power),                                 \
    SAVED(prefix "PA", radio.pa), SAVED(prefix "MaxPwr", radio.max_power),                              \
    SAVED(prefix "Pream", radio.preamble), SAVED(prefix "LNA", radio.lna),                              \
    SAVED(prefix "LNAExt", radio.lna_ext), SAVED(prefix "Mode", radio.mode),                            \
    SAVED(prefix "AX25", radio.ax25), SAVED(prefix "BR", radio.br),                                     \
    SAVED(prefix "Shaping", radio.shaping), SAVED(prefix "Encoding", radio.encoding),                   \
    SAVED(prefix "RxBoost", radio.rx_boost), SAVED_OR(prefix "CAD", radio.cad, true),                   \
    SAVED(prefix "Truncate", radio.truncate)

#define RADIO_PINS(prefix, radio)                                                                       \
    PIN(prefix "Tx", radio.tx_gpio), PIN(prefix "Rx", radio.rx_gpio),                                   \
    PIN(prefix "RST", radio.reset_gpio), PIN(prefix "DIO0", radio.dio0_gpio),                           \
    PIN(prefix "DIO1", radio.dio1_gpio), PIN(prefix "DIO2", radio.dio2_gpio),                           \
    PIN(prefix "NSS", radio.nss_gpio), PIN(prefix "SCK", radio.sclk_gpio),                              \
    PIN(prefix "MISO", radio.miso_gpio), PIN(prefix "MOSI", radio.mosi_gpio),                           \
    SAVED(prefix "TxAct", radio.tx_active), SAVED(prefix "RxAct", radio.rx_active),                     \
    SAVED(prefix "RSTAct", radio.reset_active), SAVED(prefix "NSSAct", radio.nss_active)

#define CHANNELS(prefix, station)                                                                       \
    SAVED(prefix "TlmAvg", station##_tlm_avg), SAVED(prefix "TlmSen", station##_tlm_sensor),            \
    SAVED(prefix "TlmPrec", station##_tlm_precision),                                                   \
    SAVED_OR(prefix "TlmFactor", station##_tlm_factor, 1),                                              \
    SAVED(prefix "TlmOffset", station##_tlm_offset),                                                    \
    SAVED(prefix "TlmPARM", station##_tlm_PARM), SAVED(prefix "TlmUNIT", station##_tlm_UNIT),           \
    SAVED(prefix "TlmEQNS", station##_tlm_EQNS)
// clang-format on

// All keys, in the order of the file. Old firmware reads the file too, so no key may
// change its name. The limits of the values are in src/settings.
constexpr Entry allEntries[] = {
    SAVED_OR("txTimeSlot", tx_timeslot, 2000),
    SAVED("syncTime", synctime),
    SAVED("timeZone", timeZone),
    SAVED("ntpHost", ntp_host),
    SAVED("WiFiMode", wifi_mode),
    SAVED("WiFiPwr", wifi_power),
    SAVED("WiFiAPCH", wifi_ap_ch),
    SAVED_OR("WiFiAP_SSID", wifi_ap_ssid, "ESP32LoRa"),
    SAVED_OR("WiFiAP_PASS", wifi_ap_pass, "aprsthnetwork"),
    ROWS("WiFiSTA", wifi_sta, network),
    RADIO("rf", rf),
    fw::table::from<Entry>(fw::feature::rf2),
    RADIO("rf1", rf1),
    fw::table::from<Entry>(true),
    // IGate
    SAVED("igateEn", igate_en),
    SAVED("igateBcn", igate_bcn),
    SAVED("rf2inet", rf2inet),
    SAVED("inet2rf", inet2rf),
    SAVED("igatePos2rf", igate_loc2rf),
    SAVED("igatePos2inet", igate_loc2inet),
    fw::table::from<Entry>(fw::feature::rf2),
    SAVED("igatePos2rf2", igate_loc2rf2),
    fw::table::from<Entry>(true),
    SAVED("rf2inetFilter", rf2inetFilter),
    SAVED("inet2rfFiltger", inet2rfFilter),
    SAVED("igateSSID", igate_ssid),
    SAVED("igatePort", aprs_port),
    SAVED_OR("igateMycall", igate_mycall, "NOCALL"),
    SAVED("igateHost", igate_host),
    SAVED("igateFilter", igate_filter),
    SAVED("igateGPS", igate_gps),
    SAVED("igateTime", igate_timestamp),
    SAVED("igateLAT", igate_lat),
    SAVED("igateLON", igate_lon),
    SAVED("igateALT", igate_alt),
    atLeast(shortest::beacon, SAVED_OR("igateINV", igate_interval, factory::beacon)),
    SAVED("igateSymbol", igate_symbol),
    SAVED("igateObject", igate_object),
    SAVED("igatePHG", igate_phg),
    SAVED("igatePath", igate_path),
    SAVED("igateComment", igate_comment),
    SAVED("igateSTSIntv", igate_sts_interval),
    SAVED("igateStatus", igate_status),
    CHANNELS("igate", igate),
    // Digipeater
    SAVED("digiEn", digi_en),
    SAVED("digiAuto", digi_auto),
    SAVED("digiPos2rf", digi_loc2rf),
    SAVED("digiPos2inet", digi_loc2inet),
    fw::table::from<Entry>(fw::feature::rf2),
    SAVED("digiPos2rf2", digi_loc2rf2),
    fw::table::from<Entry>(true),
    SAVED("digiTime", digi_timestamp),
    SAVED("digiSSID", digi_ssid),
    SAVED("digiMycall", digi_mycall),
    SAVED("digiPath", digi_path),
    SAVED("digiDelay", digi_delay),
    SAVED("digiFilter", digiFilter),
    SAVED("digiBcn", digi_bcn),
    SAVED("digiAlt", digi_alt),
    SAVED("digiGPS", digi_gps),
    SAVED("digiLAT", digi_lat),
    SAVED("digiLON", digi_lon),
    atLeast(shortest::beacon, SAVED_OR("digiINV", digi_interval, factory::beacon)),
    SAVED("digiSymbol", digi_symbol),
    SAVED("digiPHG", digi_phg),
    SAVED("digiComment", digi_comment),
    SAVED("digiSTSIntv", digi_sts_interval),
    SAVED("digiStatus", digi_status),
    CHANNELS("digi", digi),
    // Tracker
    SAVED("trkEn", trk_en),
    SAVED("trkPos2rf", trk_loc2rf),
    SAVED("trkPos2inet", trk_loc2inet),
    fw::table::from<Entry>(fw::feature::rf2),
    SAVED("trkPos2rf2", trk_loc2rf2),
    fw::table::from<Entry>(true),
    SAVED("trkTime", trk_timestamp),
    SAVED("trkSSID", trk_ssid),
    SAVED("trkMycall", trk_mycall),
    SAVED("trkPath", trk_path),
    SAVED("trkGPS", trk_gps),
    SAVED("trkLAT", trk_lat),
    SAVED("trkLON", trk_lon),
    SAVED("trkALT", trk_alt),
    atLeast(shortest::tracker, SAVED_OR("trkINV", trk_interval, factory::tracker)),
    SAVED("trkSmart", trk_smartbeacon),
    SAVED("trkCompress", trk_compress),
    SAVED("trkOptAlt", trk_altitude),
    SAVED("trkLog", trk_log),
    SAVED("trkOptRSSI", trk_rssi),
    SAVED("trkOptSNR", trk_snr),
    SAVED("trkOptFreq", trk_freqerr),
    SAVED("trkHSpeed", trk_hspeed),
    SAVED_OR("trkLSpeed", trk_lspeed, 2),
    atLeast(shortest::moving, SAVED_OR("trkMaxInv", trk_maxinterval, factory::moving)),
    atLeast(shortest::turn, SAVED_OR("trkMinInv", trk_mininterval, factory::turn)),
    SAVED("trkMinDir", trk_minangle),
    atLeast(shortest::standing, SAVED_OR("trkSlowInv", trk_slowinterval, factory::standing)),
    SAVED("trkSymbol", trk_symbol),
    SAVED("trkSymbolMove", trk_symmove),
    SAVED("trkSymbolStop", trk_symstop),
    SAVED("trkItem", trk_item),
    SAVED("trkComment", trk_comment),
    SAVED("trkSTSIntv", trk_sts_interval),
    SAVED("trkStatus", trk_status),
    CHANNELS("trk", trk),
    // Weather
    SAVED("wxEn", wx_en),
    SAVED("wxTx2rf", wx_2rf),
    SAVED("wxTx2inet", wx_2inet),
    fw::table::from<Entry>(fw::feature::rf2),
    SAVED("wxTx2rf2", wx_2rf2),
    fw::table::from<Entry>(true),
    SAVED("wxTime", wx_timestamp),
    SAVED("wxSSID", wx_ssid),
    SAVED("wxMycall", wx_mycall),
    SAVED("wxPath", wx_path),
    SAVED("wxGPS", wx_gps),
    SAVED("wxLAT", wx_lat),
    SAVED("wxLON", wx_lon),
    SAVED("wxALT", wx_alt),
    atLeast(shortest::weather, SAVED_OR("wxInv", wx_interval, factory::weather)),
    SAVED("wxFlage", wx_flage),
    SAVED("wxObject", wx_object),
    SAVED("wxComment", wx_comment),
    SAVED("wxSenEn", wx_sensor_enable),
    SAVED("wxSenAvg", wx_sensor_avg),
    SAVED("wxSenCH", wx_sensor_ch),
    // Telemetry
    SAVED("tlmEn", tlm0_en),
    SAVED("tlmTx2rf", tlm0_2rf),
    SAVED("tlmTx2inet", tlm0_2inet),
    fw::table::from<Entry>(fw::feature::rf2),
    SAVED("tlmTx2rf2", tlm0_2rf2),
    fw::table::from<Entry>(true),
    SAVED("tlmSSID", tlm0_ssid),
    SAVED("tlmMycall", tlm0_mycall),
    SAVED("tlmPath", tlm0_path),
    atLeast(shortest::telemetry, SAVED_OR("tlmInfoInv", tlm0_info_interval, factory::telemetryNames)),
    atLeast(shortest::telemetry, SAVED_OR("tlmDataInv", tlm0_data_interval, factory::telemetry)),
    SAVED("tlmBIT", tlm0_BITS_Active),
    SAVED("tlmComment", tlm0_comment),
    SAVED("tlmEQNS", tlm0_EQNS),
    SAVED("tlmPARM", tlm0_PARM),
    SAVED("tlmUNIT", tlm0_UNIT),
    SAVED("tlmDataCH", tml0_data_channel),
    // Display
    SAVED("dspEn", oled_enable),
    SAVED("dspTOut", oled_timeout),
    SAVED("dspDim", dim),
    SAVED("dspContrast", contrast),
    SAVED("dspBright", disp_brightness),
    SAVED("dspStartUp", startup),
    SAVED("dspDelay", dispDelay),
    SAVED("dspDxFilter", filterDistant),
    SAVED("dspHUp", h_up),
    SAVED("dspTX", tx_display),
    SAVED("dspRX", rx_display),
    SAVED("dspFilter", dispFilter),
    SAVED("dspRF", dispRF),
    SAVED("dspINET", dispINET),
    SAVED("dspFlip", disp_flip),
    // VPN
    SAVED("vpnEn", vpn),
    SAVED("vpnPort", wg_port),
    SAVED("vpnPeer", wg_peer_address),
    SAVED("vpnLocal", wg_local_address),
    SAVED("vpnNetmark", wg_netmask_address),
    SAVED("vpnGW", wg_gw_address),
    SAVED("vpnPubKey", wg_public_key),
    SAVED("vpnPriKey", wg_private_key),
    SAVED("vpnPSK", wg_preshared_key),
    SAVED("vpnKeep", wg_keepalive),
    SAVED("vpnAllowed", wg_allowed_ips),
    SAVED("vpnMTU", wg_mtu),
    // System
    SAVED("httpUser", http_username),
    SAVED("httpPass", http_password),
    SAVED("webLang", web_language),
    SAVED("path", path),
    // GNSS
    SAVED("gnssEn", gnss_enable),
    SAVED("gnssCH", gnss_channel),
    PIN("gnssPPS", gnss_pps_gpio),
    SAVED("gnssTCPPort", gnss_tcp_port),
    SAVED("gnssTCPHost", gnss_tcp_host),
    SAVED("gnssAT", gnss_at_command),
    SAVED("customWiring", custom_wiring),
    // Pins of the radios
    RADIO_PINS("rf", rf),
    fw::table::from<Entry>(fw::feature::rf2),
    RADIO_PINS("rf1", rf1),
    fw::table::from<Entry>(true),
    // I2C
    SAVED("i2cEn", i2c_enable),
    PIN("i2cSDA", i2c_sda_pin),
    PIN("i2cSCK", i2c_sck_pin),
    SAVED("i2cFreq", i2c_freq),
    fw::table::from<Entry>(SOC_I2C_NUM > 1),
    SAVED("i2c1En", i2c1_enable),
    PIN("i2c1SDA", i2c1_sda_pin),
    PIN("i2c1SCK", i2c1_sck_pin),
    SAVED("i2c1Freq", i2c1_freq),
    fw::table::from<Entry>(true),
    // 1-Wire
    SAVED("oneWireEn", onewire_enable),
    PIN("oneWireIO", onewire_gpio),
    // UART
    SAVED("uart0En", uart0_enable),
    SAVED("uart0BR", uart0_baudrate),
    PIN("uart0TX", uart0_tx_gpio),
    PIN("uart0RX", uart0_rx_gpio),
    PIN("uart0RTS", uart0_rts_gpio),
    SAVED("uart1En", uart1_enable),
    SAVED("uart1BR", uart1_baudrate),
    PIN("uart1TX", uart1_tx_gpio),
    PIN("uart1RX", uart1_rx_gpio),
    PIN("uart1RTS", uart1_rts_gpio),
    fw::table::from<Entry>(SOC_UART_NUM > 2),
    SAVED("uart2En", uart2_enable),
    SAVED("uart2BR", uart2_baudrate),
    PIN("uart2TX", uart2_tx_gpio),
    PIN("uart2RX", uart2_rx_gpio),
    fw::table::from<Entry>(true),
    // Modbus
    SAVED("modbusEn", modbus_enable),
    SAVED("modbusAddr", modbus_address),
    SAVED("modbusCh", modbus_channel),
    PIN("modbusDE", modbus_de_gpio),
    // Counter
    SAVED("cnt0En", counter0_enable),
    SAVED("cnt0Act", counter0_active),
    PIN("cnt0IO", counter0_gpio),
    SAVED("cnt1En", counter1_enable),
    SAVED("cnt1Act", counter1_active),
    PIN("cnt1IO", counter1_gpio),
    // External TNC
    SAVED("extTNCEn", ext_tnc_enable),
    SAVED("extTNCCh", ext_tnc_channel),
    SAVED("extTNCMode", ext_tnc_mode),
    // Power control
    SAVED("pwrEn", pwr_en),
    SAVED("pwrMode", pwr_mode),
    SAVED_OR("pwrSleep", pwr_sleep_interval, factory::sleep),
    SAVED("pwrStanby", pwr_stanby_delay),
    SAVED("pwrSleepAct", pwr_sleep_activate),
    PIN("pwrIO", pwr_gpio),
    SAVED("pwrIOAct", pwr_active),
    fw::table::from<Entry>(fw::feature::bluetooth),
    SAVED("btSlave", bt_slave),
    SAVED("btMaster", bt_master),
    SAVED("btMode", bt_mode),
    // btPower of older files was a step that nothing used.
    SAVED_OR("btTxPower", bt_power, fw::ble::highestPower),
    SAVED("btPin", bt_pin),
    SAVED("btName", bt_name),
    fw::table::from<Entry>(fw::feature::bluetooth && !fw::chip::esp32),
    SAVED("btUUID", bt_uuid),
    SAVED("btUUIDRx", bt_uuid_rx),
    SAVED("btUUIDTx", bt_uuid_tx),
    fw::table::from<Entry>(true),
    SAVED("logFile", log),
    {sensorUnitsKey, Form::UnitsVersion},
    ROWS(sensorsKey, sensor, sensorRow),
    SAVED("sensorNotes", sensor_notes),
    // PPP modem
    fw::table::from<Entry>(fw::feature::pppos),
    SAVED("pppEn", ppp_enable),
    SAVED("pppAPN", ppp_apn),
    PIN("pppRST", ppp_rst_gpio),
    SAVED("pppRSTAct", ppp_rst_active),
    PIN("pppTX", ppp_tx_gpio),
    PIN("pppRX", ppp_rx_gpio),
    PIN("pppRTS", ppp_rts_gpio),
    PIN("pppDTR", ppp_dtr_gpio),
    PIN("pppCTS", ppp_cts_gpio),
    PIN("pppRI", ppp_ri_gpio),
    PIN("pppPWR", ppp_pwr_gpio),
    SAVED("pppPWRAct", ppp_pwr_active),
    SAVED("pppRSTDelay", ppp_rst_delay),
    SAVED("pppPin", ppp_pin),
    SAVED("pppSerial", ppp_serial),
    SAVED("pppSerialBaudrate", ppp_serial_baudrate),
    SAVED("pppModel", ppp_model),
    SAVED("pppFlow", ppp_flow_ctrl),
    SAVED("pppGNSS", ppp_gnss),
    SAVED("pppNAPT", ppp_napt),
    fw::table::from<Entry>(fw::feature::mqtt),
    SAVED("mqttEnable", en_mqtt),
    SAVED("mqttHost", mqtt_host),
    SAVED("mqttTopic", mqtt_topic),
    SAVED("mqttSub", mqtt_subscribe),
    SAVED("mqttTopicFlag", mqtt_topic_flag),
    SAVED("mqttSubFlag", mqtt_subscribe_flag),
    SAVED("mqttPort", mqtt_port),
    SAVED("mqttUser", mqtt_user),
    SAVED("mqttPass", mqtt_pass),
    fw::table::from<Entry>(fw::feature::syslog),
    SAVED("syslogEnable", en_syslog),
    SAVED("syslogHost", syslog_server),
    SAVED_OR("syslogPort", syslog_port, 514),
    SAVED_OR("syslogLevel", syslog_level, 3),
    SAVED("syslogLogPage", syslog_log_page),
    fw::table::from<Entry>(true),
    SAVED("trkMicEType", trk_mice_type),
    SAVED("trkTlmInv", trk_tlm_interval),
    SAVED("digiTlmInv", digi_tlm_interval),
    SAVED("igateTlmInv", igate_tlm_interval),
    SAVED("hostName", host_name),
    SAVED("resetTimeout", reset_timeout),
    SAVED("cmdOnMqtt", at_cmd_mqtt),
    {commandModeKey, Form::CommandMode},
    SAVED("cmdOnBluetooth", at_cmd_bluetooth),
    SAVED("cmdOnUart", at_cmd_uart),
    SAVED("msgEnable", msg_enable),
    SAVED("msgMycall", msg_mycall),
    SAVED("msgRf", msg_rf),
    SAVED("msgInet", msg_inet),
    fw::table::from<Entry>(fw::feature::rf2),
    SAVED("msgRf2", msg_rf2),
    fw::table::from<Entry>(true),
    SAVED("msgPath", msg_path),
    SAVED("msgEncrypt", msg_encrypt),
    SAVED("msgAESKey", msg_key),
    SAVED("msgRetry", msg_retry),
    atLeast(shortest::retry, SAVED_OR("msgInterval", msg_interval, factory::retry)),
};
constexpr auto entries = fw::table::kept<allEntries>();

constexpr size_t countAbsent()
{
    bool have = true;
    size_t count = 0;
    for (const Entry &entry : allEntries)
        if (entry.key[0] == fw::table::present || entry.key[0] == fw::table::absent)
            have = entry.key[0] == fw::table::present;
        else
            count += !have;
    return count;
}

// The keys of the sections that this build leaves out. Only their names are linked.
constexpr auto absentKeys()
{
    std::array<const char *, countAbsent()> keys{};
    bool have = true;
    size_t count = 0;
    for (const Entry &entry : allEntries)
        if (entry.key[0] == fw::table::present || entry.key[0] == fw::table::absent)
            have = entry.key[0] == fw::table::present;
        else if (!have)
            keys[count++] = entry.key;
    return keys;
}
constexpr auto absent = absentKeys();

template <typename T> T &at(void *base, const Entry &entry) { return *reinterpret_cast<T *>(static_cast<char *>(base) + entry.offset); }
template <typename T> const T &at(const void *base, const Entry &entry)
{
    return *reinterpret_cast<const T *>(static_cast<const char *>(base) + entry.offset);
}

// Writes a number that a load reads as the same float. The library writes only six decimals,
// which moves a position by meters and leaves two digits of 0.0000125. With nine digits,
// also if they are zeros, it reads through a double. It writes -0 as 0, and EQNS on the
// air has the sign.
void writeFloat(JsonVariant target, float value)
{
    const bool whole = std::fabs(value) < 1e6f && value == std::trunc(value) && !(value == 0 && std::signbit(value));
    if (!std::isfinite(value) || whole)
    {
        target.set(value);
        return;
    }
    char text[20];
    snprintf(text, sizeof(text), std::fabs(value) < 1e6f ? "%#.9g" : "%.8e", value);
    target.set(serialized(text));
}

void writeUnit(JsonVariant target, const char *unit)
{
    char text[unitBytes + sizeof(unitMark)];
    copyUnit(text, unit);
    strcat(text, unitMark);
    target.set(text);
}

// Where the mark begins, or null.
const char *markOf(const char *unit)
{
    const size_t length = strlen(unit), mark = strlen(unitMark);
    return length >= mark && !strcmp(unit + length - mark, unitMark) ? unit + length - mark : nullptr;
}

void writeValue(const Entry &entry, const void *base, JsonVariant target)
{
    switch (entry.store)
    {
    case Store::Bool: target.set(at<bool>(base, entry)); break;
    case Store::U8: target.set(at<uint8_t>(base, entry)); break;
    case Store::I8: target.set(at<int8_t>(base, entry)); break;
    case Store::U16: target.set(at<uint16_t>(base, entry)); break;
    case Store::I32: target.set(at<int32_t>(base, entry)); break;
    case Store::U32: target.set(at<uint32_t>(base, entry)); break;
    case Store::F32: writeFloat(target, at<float>(base, entry)); break;
    case Store::Chars:
        if (entry.marked)
            writeUnit(target, &at<char>(base, entry));
        else
            target.set(&at<char>(base, entry));
        break;
    }
}

template <typename T> void readNumber(const Entry &entry, void *base, JsonVariantConst source)
{
    // Without a value for a missing key, a wrong type reads as the library converts it.
    at<T>(base, entry) = entry.missing && !source.is<T>() ? T(entry.missing) : source.as<T>();
}

// Older versions and AT took values that stop the program or let the device send without
// a pause, see settings/pins.h and settings/intervals.h.
void makeSafe(const Entry &entry, void *base)
{
    if (entry.pin && at<int8_t>(base, entry) >= 0 && !usablePin(at<int8_t>(base, entry)))
    {
        log_w("Setting %s: the memory needs pin %d", entry.key, at<int8_t>(base, entry));
        at<int8_t>(base, entry) = -1;
    }
    if (!entry.least)
        return;
    const bool small = entry.store == Store::U8;
    if ((small ? at<uint8_t>(base, entry) : at<uint16_t>(base, entry)) >= entry.least)
        return;
    log_w("Setting %s raised to %u", entry.key, entry.least);
    if (small)
        at<uint8_t>(base, entry) = entry.least;
    else
        at<uint16_t>(base, entry) = entry.least;
}

void readValue(const Entry &entry, void *base, JsonVariantConst source)
{
    switch (entry.store)
    {
    case Store::Bool: readNumber<bool>(entry, base, source); break;
    case Store::U8: readNumber<uint8_t>(entry, base, source); break;
    case Store::I8: readNumber<int8_t>(entry, base, source); break;
    case Store::U16: readNumber<uint16_t>(entry, base, source); break;
    case Store::I32: readNumber<int32_t>(entry, base, source); break;
    case Store::U32: readNumber<uint32_t>(entry, base, source); break;
    case Store::F32: readNumber<float>(entry, base, source); break;
    case Store::Chars:
        strlcpy(&at<char>(base, entry), source | entry.text, entry.size);
        if (const char *mark = entry.marked ? markOf(&at<char>(base, entry)) : nullptr)
            (&at<char>(base, entry))[mark - &at<char>(base, entry)] = 0;
        break;
    }
}

// Calls visit(part, base of the part, index in the list) for each value of a list.
template <typename Base, typename Visit> void eachOf(const Entry &list, Base *base, Visit visit)
{
    using Byte = typename std::conditional<std::is_const<Base>::value, const char, char>::type;
    Byte *start = static_cast<Byte *>(base);
    const unsigned parts = list.row ? list.parts : 1;
    for (unsigned i = 0; i < list.count; ++i)
        for (unsigned part = 0; part < parts; ++part)
        {
            if (list.row)
                visit(list.row[part], start + list.offset + i * list.stride, i * parts + part);
            else
                visit(list, start + i * list.size, i);
        }
}

// The limits of the radio that a load has always applied.
void limitRadio(RadioConfig &radio, int offset, int gain, int maxPower, int lnaGain)
{
    radio.freq_offset = constrain(offset, -RF_FREQ_OFFSET_MAX, RF_FREQ_OFFSET_MAX);
    radio.pa = constrain(gain, 0, 30);
    radio.max_power = maxPower;
    if (radio.max_power < 1)
        radio.max_power = 30; // default when the key is missing (old configs)
    radio.max_power = constrain(radio.max_power, 1, 60);
    if (radio.max_power <= radio.pa)
        radio.max_power = radio.pa + 1;
    radio.lna_ext = constrain(lnaGain, 0, 30);
}

// The PA of a board must not get more than it stands, see board/radio_drive.h.
bool lowerDrive(unsigned number, RadioConfig &radio)
{
    const int8_t safe = fw::board::safeDrive(number, radio.power);
    if (safe == radio.power)
        return false;
    log_w("RF%u: %d dBm is too much for the PA of this board, now %d", number, radio.power, safe);
    radio.power = safe;
    return true;
}

namespace {

} // namespace

// What older versions have written in another way. True if the settings now differ from
// the file and should be saved.
bool convertOldFile(const JsonDocument &doc, Configuration &config)
{
    if constexpr (fw::feature::pppos)
        if (doc["pppFlow"].isNull())
            config.ppp_flow_ctrl = doc["pppFlowCtrl"];
    constexpr int8_t lna = board::profile.radio[0].pins.rxEnable;
    if (board::profile.radio[0].lnaWasTx && config.rf.tx_gpio == lna && config.rf.rx_gpio == -1)
    {
        config.rf.tx_gpio = -1;
        config.rf.rx_gpio = lna;
    }
    if (doc["msgEnable"].isNull())
    {
        config.msg_enable = true;
        config.msg_encrypt = false;
        config.msg_rf = true;
        config.msg_inet = true;
        if constexpr (fw::feature::rf2)
            config.msg_rf2 = false;
        config.msg_retry = 3;
        config.msg_interval = factory::retry;
        config.msg_path = 9;
        strlcpy(config.msg_key, fw::messages::factoryKey, sizeof(config.msg_key));
        strlcpy(config.msg_mycall, "NOCALL", sizeof(config.msg_mycall));
    }
    const int version = doc[sensorUnitsKey];
    if (version >= sensorUnitsVersion)
        return false;
    uint16_t markedRows = 0;
    constexpr unsigned parts = std::extent<decltype(sensorRow)>::value; // The unit is the last one.
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
        if (markOf(doc[sensorsKey][i * parts + parts - 1] | ""))
            markedRows |= uint16_t{1} << i;
    normalizeSettings(config, version, markedRows);
    return true; // Also without a change, for the version and the marks.
}

} // namespace

void toJson(const Configuration &config, JsonDocument &doc)
{
    for (const Entry &entry : entries)
    {
        const JsonString key(entry.key, true); // The document keeps the pointer.
        switch (entry.form)
        {
        case Form::UnitsVersion: doc[key] = sensorUnitsVersion; break;
        case Form::CommandMode: doc[key] = wordOf(config.message_commands); break;
        case Form::Value: writeValue(entry, &config, doc[key].to<JsonVariant>()); break;
        case Form::List:
        {
            const JsonArray list = doc[key].to<JsonArray>();
            eachOf(entry, static_cast<const void *>(&config), [&](const Entry &part, const void *base, unsigned) {
                writeValue(part, base, list.add<JsonVariant>());
            });
            break;
        }
        }
    }
}

bool markAbsentKeys(JsonDocument &filter)
{
    for (const char *key : absent)
        filter[key] = true;
    if constexpr (!fw::feature::pppos)
        filter["pppFlowCtrl"] = true; // The older name of pppFlow, see convertOldFile().
    return !filter.isNull();
}

bool fromJson(const JsonDocument &doc, Configuration &config, uint8_t *loweredDrives)
{
    config.keep_absent_keys = true;
    for (const Entry &entry : entries)
    {
        const JsonVariantConst source = doc[entry.key];
        if (entry.form == Form::Value)
        {
            readValue(entry, &config, source);
            makeSafe(entry, &config);
        }
        else if (entry.form == Form::List)
            eachOf(entry, static_cast<void *>(&config), [&](const Entry &part, void *base, unsigned index) {
                readValue(part, base, source[index]);
            });
    }
    if (!config.pwr_sleep_interval)
    {
        log_w("Setting pwrSleep set to %d", factory::sleep); // The device would wake up at once, again and again.
        config.pwr_sleep_interval = factory::sleep;
    }
    config.pwr_sleep_activate &= ACTIVATE_WAITS; // With another bit mode C would never sleep.
    config.message_commands = commandModeOf(doc);
    limitRadio(config.rf, doc["rfOffset"], doc["rfPA"], doc["rfMaxPwr"], doc["rfLNAExt"]);
    RadioConfig *const second = secondRadio(config);
    if (second)
        limitRadio(*second, doc["rf1Offset"], doc["rf1PA"], doc["rf1MaxPwr"], doc["rf1LNAExt"]);
    // Controllers that this chip lacks have no keys. AT still shows their settings.
    if constexpr (SOC_I2C_NUM < 2)
    {
        config.i2c1_enable = false;
        config.i2c1_sda_pin = config.i2c1_sck_pin = 0;
        config.i2c1_freq = 0;
    }
    if constexpr (SOC_UART_NUM < 3)
        config.uart2_enable = false;
    uint8_t lowered = lowerDrive(1, config.rf);
    if (second)
        lowered |= lowerDrive(2, *second) << 1;
    if (loweredDrives)
        *loweredDrives = lowered;
    const bool converted = convertOldFile(doc, config);
    // A file of an older version does not have it, and a device must keep its pins.
    if (wiredOtherwise(config))
        config.custom_wiring = true;
    return converted || lowered;
}

// Every version since the first one with such a file has written these keys.
bool isSettingsFile(const JsonDocument &doc)
{
    for (const char *key : settingsFileKeys)
        if (doc[key].isNull())
            return false;
    return true;
}

// "cmdOnMsg" of older firmware was on by default and let any station run commands. A
// saved true there says nothing about what the owner wants, so it is not read.
CommandMode commandModeOf(const JsonDocument &doc)
{
    const JsonVariantConst saved = doc[commandModeKey];
    if (saved.isNull())
        return doc[signedSwitchKey] ? CommandMode::Signed : CommandMode::Off;
    CommandMode mode;
    readCommandMode(saved | "", mode);
    return mode;
}

void switchOffCommands(JsonDocument &doc)
{
    doc[commandModeKey] = wordOf(CommandMode::Off);
}

} // namespace fw::settings
