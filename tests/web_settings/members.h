// Where each setting of the API is stored. Written by hand and apart from the tables in
// src/settings, so that a row there that names the wrong member shows up.
#pragma once
#include "aprs/packet_type.h"
#include "config.h"
#include <string>
#include <vector>

struct Member
{
    struct Part { void *at; size_t size; };
    std::string path, key;
    std::vector<Part> parts;
    uint16_t bits = 0; // of a 16 bit filter, or of one byte
};

inline std::vector<Member> membersOf(Configuration &c)
{
    std::vector<Member> all;
    std::string path;
    const auto add = [&](const char *key, auto &member) { all.push_back({path, key, {{&member, sizeof(member)}}}); };
    const auto bit = [&](const char *key, auto &member, uint16_t bits) { all.push_back({path, key, {{&member, sizeof(member)}}, bits}); };

    for (RadioConfig *radio : {&c.rf, &c.rf1})
    {
        path = radio == &c.rf ? "radio" : "radio2";
        add("enable", radio->en), add("chip", radio->type), add("mode", radio->mode), add("freq", radio->freq);
        add("freq_offset", radio->freq_offset), add("power", radio->power), add("pa_gain", radio->pa);
        add("max_power", radio->max_power), add("lna_gain", radio->lna_ext), add("rx_boost", radio->rx_boost);
        add("bandwidth", radio->bw), add("preamble", radio->preamble), add("sf", radio->sf), add("cr", radio->cr);
        add("sync", radio->sync), add("ax25", radio->ax25), add("truncate", radio->truncate), add("cad", radio->cad), add("bitrate", radio->br);
        add("shaping", radio->shaping), add("encoding", radio->encoding);
    }
    path = "transmit";
    add("tx_timeslot", c.tx_timeslot);
    path = "server";
    add("server", c.igate_host), add("port", c.aprs_port);

    path = "igate";
    add("enable", c.igate_en), add("callsign", c.igate_mycall), add("ssid", c.igate_ssid), add("rf_to_inet", c.rf2inet);
    add("inet_to_rf", c.inet2rf), add("server_filter", c.igate_filter);
    path = "igate_beacon";
    add("beacon", c.igate_bcn), add("interval", c.igate_interval), add("object", c.igate_object), add("symbol", c.igate_symbol);
    add("path", c.igate_path), add("comment", c.igate_comment), add("phg", c.igate_phg), add("timestamp", c.igate_timestamp);
    add("use_gnss", c.igate_gps), add("latitude", c.igate_lat), add("longitude", c.igate_lon), add("altitude", c.igate_alt);
    add("via_rf", c.igate_loc2rf), add("via_rf2", c.igate_loc2rf2), add("via_inet", c.igate_loc2inet);
    add("status", c.igate_status), add("status_interval", c.igate_sts_interval), add("telemetry_every", c.igate_tlm_interval);

    path = "message";
    add("enable", c.msg_enable), add("message_call", c.msg_mycall), add("via_rf", c.msg_rf), add("via_rf2", c.msg_rf2), add("via_inet", c.msg_inet);
    add("encrypt", c.msg_encrypt), add("aes_key", c.msg_key), add("retries", c.msg_retry), add("ack_timeout", c.msg_interval), add("path", c.msg_path);

    path = "digi";
    add("enable", c.digi_en), add("backup", c.digi_auto), add("callsign", c.digi_mycall), add("ssid", c.digi_ssid);
    add("repeat_delay", c.digi_delay);
    path = "digi_beacon";
    add("beacon", c.digi_bcn), add("interval", c.digi_interval), add("symbol", c.digi_symbol), add("path", c.digi_path);
    add("comment", c.digi_comment), add("phg", c.digi_phg), add("timestamp", c.digi_timestamp), add("use_gnss", c.digi_gps);
    add("latitude", c.digi_lat), add("longitude", c.digi_lon), add("altitude", c.digi_alt), add("via_rf", c.digi_loc2rf);
    add("via_rf2", c.digi_loc2rf2), add("via_inet", c.digi_loc2inet), add("status", c.digi_status);
    add("status_interval", c.digi_sts_interval), add("telemetry_every", c.digi_tlm_interval);

    path = "tracker";
    add("enable", c.trk_en), add("callsign", c.trk_mycall), add("ssid", c.trk_ssid), add("object", c.trk_item);
    add("path", c.trk_path), add("comment", c.trk_comment), add("timestamp", c.trk_timestamp), add("compress", c.trk_compress);
    add("mice_type", c.trk_mice_type), add("send_altitude", c.trk_altitude), add("via_rf", c.trk_loc2rf);
    add("via_rf2", c.trk_loc2rf2), add("via_inet", c.trk_loc2inet), add("status", c.trk_status);
    add("status_interval", c.trk_sts_interval), add("telemetry_every", c.trk_tlm_interval), add("ask_rssi", c.trk_rssi);
    add("ask_snr", c.trk_snr), add("ask_freq_error", c.trk_freqerr);
    path = "tracker_position";
    add("use_gnss", c.trk_gps), add("latitude", c.trk_lat), add("longitude", c.trk_lon), add("altitude", c.trk_alt);
    add("smart", c.trk_smartbeacon), add("interval", c.trk_interval), add("symbol", c.trk_symbol);
    add("symbol_moving", c.trk_symmove), add("symbol_standing", c.trk_symstop), add("slow_speed", c.trk_lspeed);
    add("fast_speed", c.trk_hspeed), add("standing_interval", c.trk_slowinterval), add("moving_interval", c.trk_maxinterval);
    add("turn_interval", c.trk_mininterval), add("turn_angle", c.trk_minangle);

    path = "weather";
    add("enable", c.wx_en), add("callsign", c.wx_mycall), add("ssid", c.wx_ssid), add("object", c.wx_object);
    add("comment", c.wx_comment), add("path", c.wx_path), add("interval", c.wx_interval), add("timestamp", c.wx_timestamp);
    add("via_rf", c.wx_2rf), add("via_rf2", c.wx_2rf2), add("via_inet", c.wx_2inet), add("use_gnss", c.wx_gps);
    add("latitude", c.wx_lat), add("longitude", c.wx_lon), add("altitude", c.wx_alt);
    path = "weather_sources";
    // The order of the WX_ flags in weather/binding.h.
    unsigned source = 0;
    for (const char *key : {"wind_dir", "wind_speed", "wind_gust", "temperature", "rain", "rain_24h", "rain_midnight",
                            "humidity", "pressure", "luminosity", "snow", "soil_temp", "soil_moisture", "water_temp",
                            "water_tds", "water_level", "pm25", "pm10", "co2", "ch2o", "tvoc", "uv", "sound",
                            "battery_volt", "battery_current", "solar_volt"})
    {
        all.push_back({path, key, {{&c.wx_sensor_enable[source], 1}, {&c.wx_sensor_avg[source], 1}, {&c.wx_sensor_ch[source], 1}}});
        ++source;
    }
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        SensorInfo &sensor = c.sensor[i];
        path = "sensor/" + std::to_string(i + 1);
        add("enable", sensor.enable), add("name", sensor.parm), add("unit", sensor.unit);
        all.push_back({path, "type", {{&sensor.type, sizeof(sensor.type)}, {sensor.unit, sizeof(sensor.unit)}}}); // It decides on the unit.
        add("input", sensor.port), add("address", sensor.address), add("sample_time", sensor.samplerate);
        add("average_time", sensor.averagerate), add("factor_a", sensor.eqns[0]), add("factor_b", sensor.eqns[1]);
        add("factor_c", sensor.eqns[2]);
    }

    path = "telemetry";
    add("enable", c.tlm0_en), add("callsign", c.tlm0_mycall), add("ssid", c.tlm0_ssid), add("path", c.tlm0_path);
    add("comment", c.tlm0_comment), add("interval", c.tlm0_data_interval), add("names_interval", c.tlm0_info_interval);
    add("via_rf", c.tlm0_2rf), add("via_rf2", c.tlm0_2rf2), add("via_inet", c.tlm0_2inet);
    for (unsigned i = 0; i < 13; ++i)
    {
        path = i < 5 ? "telemetry_number/" + std::to_string(i + 1) : "telemetry_bit/" + std::to_string(i - 4);
        add(i < 5 ? "counter" : "state", c.tml0_data_channel[i]), add("name", c.tlm0_PARM[i]), add("unit", c.tlm0_UNIT[i]);
        if (i < 5)
            add("factor_a", c.tlm0_EQNS[i][0]), add("factor_b", c.tlm0_EQNS[i][1]), add("factor_c", c.tlm0_EQNS[i][2]);
        else
            bit("active_high", c.tlm0_BITS_Active, 1 << (i - 5));
    }
#define CHANNELS(name, member)                                                                                      \
    for (unsigned i = 0; i < 5; ++i)                                                                                \
    {                                                                                                               \
        path = name + std::to_string(i + 1);                                                                        \
        add("sensor", c.member##_sensor[i]), add("name", c.member##_PARM[i]), add("unit", c.member##_UNIT[i]);      \
        add("precision", c.member##_precision[i]), add("factor", c.member##_factor[i]), add("offset", c.member##_offset[i]); \
        add("factor_a", c.member##_EQNS[i][0]), add("factor_b", c.member##_EQNS[i][1]), add("factor_c", c.member##_EQNS[i][2]); \
    }
    CHANNELS("igate_channel/", igate_tlm)
    CHANNELS("digi_channel/", digi_tlm)
    CHANNELS("tracker_channel/", trk_tlm)
#undef CHANNELS

    for (const auto &[name, filter] : {std::pair<const char *, uint16_t *>{"rf_to_inet", &c.rf2inetFilter},
                                       {"inet_to_rf", &c.inet2rfFilter}, {"digi_filter", &c.digiFilter}, {"display_filter", &c.dispFilter}})
    {
        path = name;
        bit("pass_message", *filter, FILTER_MESSAGE), bit("pass_position", *filter, FILTER_POSITION);
        bit("pass_object", *filter, FILTER_OBJECT), bit("pass_item", *filter, FILTER_ITEM);
        bit("pass_weather", *filter, FILTER_WX), bit("pass_telemetry", *filter, FILTER_TELEMETRY);
        bit("pass_status", *filter, FILTER_STATUS), bit("pass_query", *filter, FILTER_QUERY), bit("pass_buoy", *filter, FILTER_BUOY);
        bit("pass_mice", *filter, FILTER_MICE), bit("pass_thirdparty", *filter, FILTER_THIRDPARTY);
        if (filter == &c.rf2inetFilter)
            bit("pass_all", *filter, FILTER_ENABLE_ALL);
    }
    path = "wifi";
    bit("enable", c.wifi_mode, WIFI_STA_FIX), add("wifi_power", c.wifi_power);
    for (unsigned row = 0; row < 5; ++row)
    {
        path = "wifi_station/" + std::to_string(row + 1);
        add("enable", c.wifi_sta[row].enable), add("network", c.wifi_sta[row].wifi_ssid), add("wifi_password", c.wifi_sta[row].wifi_pass);
    }
    path = "wifi_own";
    bit("enable", c.wifi_mode, WIFI_AP_FIX), add("network", c.wifi_ap_ssid), add("wifi_password", c.wifi_ap_pass);
    path = "vpn";
    add("enable", c.vpn), add("server", c.wg_peer_address), add("port", c.wg_port), add("vpn_address", c.wg_local_address);
    add("netmask", c.wg_netmask_address), add("gateway", c.wg_gw_address), add("public_key", c.wg_public_key), add("private_key", c.wg_private_key);
    add("preshared_key", c.wg_preshared_key), add("keepalive", c.wg_keepalive), add("allowed_ips", c.wg_allowed_ips), add("mtu", c.wg_mtu);
    path = "mqtt";
    add("enable", c.en_mqtt), add("server", c.mqtt_host), add("port", c.mqtt_port), add("user", c.mqtt_user), add("password", c.mqtt_pass);
    path = "syslog";
    add("enable", c.en_syslog), add("server", c.syslog_server), add("port", c.syslog_port), add("level", c.syslog_level), add("log_page", c.syslog_log_page);
    path = "mqtt_topics";
    add("topic", c.mqtt_topic), add("subscribe", c.mqtt_subscribe), bit("mqtt_packets", c.mqtt_topic_flag, 1);
    bit("mqtt_weather", c.mqtt_topic_flag, 2);
    path = "bluetooth";
    add("enable", c.bt_master), add("bt_mode", c.bt_mode), add("bt_name", c.bt_name), add("bt_pin", c.bt_pin), add("bt_power", c.bt_power);
    add("bt_service", c.bt_uuid), add("bt_receive", c.bt_uuid_rx), add("bt_send", c.bt_uuid_tx);
    path = "gnss";
    add("enable", c.gnss_enable), add("gnss_port", c.gnss_channel), add("server", c.gnss_tcp_host), add("port", c.gnss_tcp_port);
    add("gnss_command", c.gnss_at_command);
    for (RadioConfig *radio : {&c.rf, &c.rf1})
    {
        path = radio == &c.rf ? "radio_pins" : "radio2_pins";
        add("cs_pin", radio->nss_gpio), add("reset_pin", radio->reset_gpio), add("irq_pin", radio->dio1_gpio);
        add("busy_pin", radio->dio0_gpio), add("rx_switch_pin", radio->rx_gpio), add("tx_switch_pin", radio->tx_gpio);
        if (radio == &c.rf)
            add("sclk_pin", radio->sclk_gpio), add("miso_pin", radio->miso_gpio), add("mosi_pin", radio->mosi_gpio);
    }
#define UART(row, member)                                                                                           \
    path = "uart/" row;                                                                                             \
    add("enable", c.member##_enable), add("baud_rate", c.member##_baudrate), add("rx_pin", c.member##_rx_gpio), add("tx_pin", c.member##_tx_gpio);
    UART("1", uart0)
    UART("2", uart1)
    UART("3", uart2)
#undef UART
    path = "i2c/1";
    add("enable", c.i2c_enable), add("sda_pin", c.i2c_sda_pin), add("scl_pin", c.i2c_sck_pin), add("clock", c.i2c_freq);
    path = "i2c/2";
    add("enable", c.i2c1_enable), add("sda_pin", c.i2c1_sda_pin), add("scl_pin", c.i2c1_sck_pin), add("clock", c.i2c1_freq);
    path = "commands";
    add("uart_or_usb", c.at_cmd_uart), add("by_mqtt", c.at_cmd_mqtt), add("by_bluetooth", c.at_cmd_bluetooth);
    path = "tnc";
    add("enable", c.ext_tnc_enable), add("uart_or_usb", c.ext_tnc_channel), add("protocol", c.ext_tnc_mode);
    path = "modbus";
    add("enable", c.modbus_enable), add("uart", c.modbus_channel), add("modbus_address", c.modbus_address), add("de_pin", c.modbus_de_gpio);
    path = "modem";
    add("enable", c.ppp_enable), add("apn", c.ppp_apn), add("sim_pin", c.ppp_pin), add("modem_uart", c.ppp_serial);
    add("baud_rate", c.ppp_serial_baudrate), add("rx_pin", c.ppp_rx_gpio), add("tx_pin", c.ppp_tx_gpio), add("reset_pin", c.ppp_rst_gpio);
    add("reset_high", c.ppp_rst_active), add("reset_time", c.ppp_rst_delay), add("modem_gnss", c.ppp_gnss), add("share", c.ppp_napt);
    path = "device";
    add("host_name", c.host_name), add("restart_every", c.reset_timeout);
    path = "web_login";
    add("web_user", c.http_username), add("web_password", c.http_password);
    path = "web";
    add("language", c.web_language);
    path = "clock";
    add("time_zone", c.timeZone), add("ntp_server", c.ntp_host);
    for (unsigned i = 0; i < 4; ++i)
    {
        path = "own_path/" + std::to_string(i + 1);
        add("own_path", c.path[i]);
    }
    path = "wiring";
    add("custom_wiring", c.custom_wiring);
    path = "power";
    add("enable", c.pwr_en), add("power_mode", c.pwr_mode), add("sleep_time", c.pwr_sleep_interval);
    add("standby_delay", c.pwr_stanby_delay), add("power_pin", c.pwr_gpio), add("power_high", c.pwr_active);
    path = "wait";
    bit("wait_tracker", c.pwr_sleep_activate, ACTIVATE_TRACKER), bit("wait_igate", c.pwr_sleep_activate, ACTIVATE_IGATE);
    bit("wait_digi", c.pwr_sleep_activate, ACTIVATE_DIGI), bit("wait_weather", c.pwr_sleep_activate, ACTIVATE_WX);
    bit("wait_telemetry", c.pwr_sleep_activate, ACTIVATE_TELEMETRY), bit("wait_wifi", c.pwr_sleep_activate, ACTIVATE_WIFI);
    path = "log";
    bit("log_tracker", c.log, 1), bit("log_igate", c.log, 2), bit("log_digi", c.log, 4), bit("log_weather", c.log, 8);
    bit("log_flash", c.log, 32);
    path = "display";
    add("enable", c.oled_enable), add("flip", c.disp_flip), add("brightness", c.disp_brightness), add("off_after", c.oled_timeout);
    add("popup_time", c.dispDelay), add("popup_distance", c.filterDistant), add("show_sent", c.tx_display), add("show_heard", c.rx_display), add("show_radio", c.dispRF);
    add("show_inet", c.dispINET), add("head_up", c.h_up);
    return all;
}
