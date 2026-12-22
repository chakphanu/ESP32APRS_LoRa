#include "main.h"
#include "board_defaults.h"
#include "config/factory_login.h"
#include <new>

// What holds for all boards. board_defaults.cpp has what differs.
// Non-ASCII unit labels below are UTF-8 bytes, as stored in the configuration.
void defaultConfig(Configuration &config)
{
    using namespace fw::settings;
    new (&config) Configuration{}; // Nothing of the old settings stays.

    config.synctime = true;
    config.timeZone = 7;
    config.tx_timeslot = 2000; // ms

    config.wifi_mode = WIFI_AP_STA_FIX;
    config.wifi_power = 44; // WIFI_POWER_11dBm
    config.wifi_ap_ch = 6;
    config.wifi_sta[0].enable = true;
    setText(config.wifi_sta[0].wifi_ssid, "APRSTH");
    setText(config.wifi_sta[0].wifi_pass, "aprsthnetwork");
    for (int i = 1; i < 5; i++)
    {
        config.wifi_sta[i].enable = false;
        config.wifi_sta[i].wifi_ssid[0] = 0;
        config.wifi_sta[i].wifi_pass[0] = 0;
    }
    setText(config.wifi_ap_ssid, "ESP32APRS_LoRa");
    setText(config.wifi_ap_pass, "aprsthnetwork");

    // Blutooth
#ifdef BLUETOOTH
    config.bt_slave = false;
    config.bt_master = false;
    config.bt_mode = 1; // 0-None,1-TNC2RAW,2-KISS
    config.bt_power = 3;
    setText(config.bt_name, "ESP32APRS_LoRa");
    config.bt_pin = 0;
#if !defined(CONFIG_IDF_TARGET_ESP32)
    // Bluetooth BLE
    setText(config.bt_uuid, "00000001-ba2a-46c9-ae49-01b0961f68bb");
    setText(config.bt_uuid_rx, "00000002-ba2a-46c9-ae49-01b0961f68bb");
    setText(config.bt_uuid_tx, "00000003-ba2a-46c9-ae49-01b0961f68bb");
#endif
#endif

    //--RF Module
    config.rf.en = false;
    config.rf.type = RF_SX1262;
    config.rf.freq = 433.775;
    config.rf.freq_offset = 0; // Hz
    config.rf.bw = 125.0;
    config.rf.sf = 12;
    config.rf.cr = 5;
    config.rf.sync = 0x12;
    config.rf.power = 10;
    config.rf.pa = 0;
    config.rf.max_power = 22;
    config.rf.preamble = 8;
    config.rf.lna = 1;
    config.rf.lna_ext = 0;
    config.rf.mode = 1;
    config.rf.ax25 = true;
    config.rf.br = 9.6;
    config.rf.dio2_gpio = -1;
    config.rf.shaping = 0x02;  // RADIOLIB_SHAPING_0_5;
    config.rf.encoding = 0x00; // RADIOLIB_ENCODING_NRZ;
    config.rf.rx_boost = true;
    config.rf.cad = true;
#ifdef RF2
    config.rf1.cad = true;
    config.rf1.lna_ext = 0;
    config.rf1.pa = 0;
    config.rf1.max_power = 30;
#endif

    // IGATE
    config.igate_bcn = false;
    config.igate_en = false;
    config.rf2inet = true;
    config.inet2rf = false;
    config.igate_loc2rf = false;
    config.igate_loc2inet = true;
    config.rf2inetFilter = 0xFFF; // All
    config.inet2rfFilter = config.digiFilter = FILTER_OBJECT | FILTER_ITEM | FILTER_MESSAGE | FILTER_MICE | FILTER_POSITION | FILTER_WX;
    //--APRS-IS
    config.igate_ssid = 1;
    config.aprs_port = 14580;
    setText(config.igate_mycall, "NOCALL");
    setText(config.igate_host, "aprs.nakhonthai.net");
    setText(config.igate_filter, "m/10");
    //--Position
    config.igate_gps = false;
    config.igate_lat = 13.7555;
    config.igate_lon = 100.4930;
    config.igate_alt = 0;
    config.igate_interval = 600;
    setText(config.igate_symbol, "Lz");
    memset(config.igate_object, 0, sizeof(config.igate_object));
    memset(config.igate_phg, 0, sizeof(config.igate_phg));
    config.igate_path = 8;
    setText(config.igate_comment, "");
    setText(config.igate_status, "https://github.com/nakhonthai/ESP32APRS_LoRa");
    config.igate_sts_interval = 1800;

    // DIGI REPEATER
    config.digi_en = false;
    config.digi_auto = false;
    config.digi_loc2rf = true;
    config.digi_loc2inet = false;
    config.digi_ssid = 3;
    config.digi_timestamp = false;
    setText(config.digi_mycall, "NOCALL");
    config.digi_path = 8;
    //--Position
    config.digi_gps = false;
    config.digi_lat = 13.7555;
    config.digi_lon = 100.4930;
    config.digi_alt = 0;
    config.digi_interval = 600;
    config.igate_timestamp = false;
    config.digi_delay = 0;

    setText(config.digi_symbol, "L#");
    memset(config.digi_phg, 0, sizeof(config.digi_phg));
    setText(config.digi_comment, "");
    setText(config.digi_status, "https://github.com/nakhonthai/ESP32APRS_LoRa");
    config.digi_sts_interval = 1800;

    // Tracker
    config.trk_en = false;
    config.trk_loc2rf = true;
    config.trk_loc2inet = false;
    config.trk_rssi = false;
    config.trk_ssid = 7;
    config.trk_timestamp = false;
    config.trk_path = 2;

    //--Position
    config.trk_gps = true;
    config.trk_lat = 13.7555;
    config.trk_lon = 100.4930;
    config.trk_alt = 0;
    config.trk_interval = 600;
    // Smart beacon
    config.trk_smartbeacon = true;
    config.trk_compress = true;
    config.trk_altitude = true;
    config.trk_log = true;
    config.trk_hspeed = 120;
    config.trk_lspeed = 5;
    config.trk_maxinterval = 30;
    config.trk_mininterval = 5;
    config.trk_minangle = 25;
    config.trk_slowinterval = 600;

    setText(config.trk_symbol, "/[");
    setText(config.trk_symmove, "/>");
    setText(config.trk_symstop, "\\>");
    setText(config.trk_mycall, "NOCALL");
    setText(config.trk_comment, "");
    memset(config.trk_item, 0, sizeof(config.trk_item));
    setText(config.trk_status, "https://github.com/nakhonthai/ESP32APRS_LoRa");
    config.trk_sts_interval = 1800;

    // WX
    config.wx_en = false;
    config.wx_2rf = true;
    config.wx_2inet = true;
    config.wx_ssid = 13;
    setText(config.wx_mycall, "NOCALL");
    config.wx_path = 8;
    setText(config.wx_comment, "WX MODE");
    memset(config.wx_object, 0, sizeof(config.wx_object));

    // Telemetry_0
    config.tlm0_en = false;
    config.tlm0_2rf = true;
    config.tlm0_2inet = true;
    config.tlm0_ssid = 0;
    setText(config.tlm0_mycall, "NOCALL");
    config.tlm0_path = 0;
    config.tlm0_data_interval = 600;
    config.tlm0_info_interval = 3600;
    setText(config.tlm0_PARM[0], "RF->INET");
    setText(config.tlm0_PARM[1], "INET->RF");
    setText(config.tlm0_PARM[2], "Repeater");
    setText(config.tlm0_PARM[3], "AllCount");
    setText(config.tlm0_PARM[4], "AllDrop");
    setText(config.tlm0_PARM[5], "IGATE");
    setText(config.tlm0_PARM[6], "DIGI");
    setText(config.tlm0_PARM[7], "WX");
    setText(config.tlm0_PARM[8], "SAT");
    setText(config.tlm0_PARM[9], "INET");
    setText(config.tlm0_PARM[10], "VPN");
    setText(config.tlm0_PARM[11], "4G");
    setText(config.tlm0_PARM[12], "MQTT");

    for (int i = 0; i < 5; i++)
    {
        setText(config.tlm0_UNIT[i], "Pkts");
        config.tlm0_EQNS[i][0] = 0; // a av2 + bv + c
        config.tlm0_EQNS[i][1] = 1; // b
        config.tlm0_EQNS[i][2] = 0; // c
    }
    setText(config.tlm0_UNIT[5], "En");
    setText(config.tlm0_UNIT[6], "En");
    setText(config.tlm0_UNIT[7], "En");
    setText(config.tlm0_UNIT[8], "En");
    setText(config.tlm0_UNIT[9], "ON");
    setText(config.tlm0_UNIT[10], "ON");
    setText(config.tlm0_UNIT[11], "ON");
    setText(config.tlm0_UNIT[12], "ON");
    config.tlm0_BITS_Active = 0xFF;
    config.tml0_data_channel[0] = 2;
    config.tml0_data_channel[1] = 3;
    config.tml0_data_channel[2] = 4;
    config.tml0_data_channel[3] = 1;
    config.tml0_data_channel[4] = 5;
    config.tml0_data_channel[5] = 1;
    config.tml0_data_channel[6] = 2;
    config.tml0_data_channel[7] = 3;
    config.tml0_data_channel[8] = 4;
    config.tml0_data_channel[9] = 5;
    config.tml0_data_channel[10] = 6;
    config.tml0_data_channel[11] = 7;
    config.tml0_data_channel[12] = 8;
    setText(config.tlm0_comment, "SYSTEM STATUS");

    //--Position
    config.wx_gps = false;
    config.wx_lat = 13.7555;
    config.wx_lon = 100.4930;
    config.wx_alt = 0;
    config.wx_interval = 600;
    config.wx_flage = 0;

    // OLED DISPLAY
    config.oled_enable = true;
    config.oled_timeout = 60;
    config.dim = 0;
    config.contrast = 0;
    config.startup = 0;

    // Display
    config.disp_brightness = 250;
    config.disp_flip = false;
    config.dispDelay = 3; // Popup display 3 sec
    config.dispRF = true;
    config.dispINET = false;
    config.filterDistant = 0;
    config.dispFilter = 0xFFFF; // All filter
    config.h_up = false;
    config.tx_display = true;
    config.rx_display = true;

    // afsk,TNC
    setText(config.ntp_host, "ntp.nakhonthai.net");

    // VPN Wireguard
    config.vpn = false;
    config.wg_port = 51820;
    setText(config.wg_peer_address, "vpn.nakhonthai.net");
    setText(config.wg_local_address, "192.168.1.2");
    setText(config.wg_netmask_address, "255.255.255.0");
    setText(config.wg_gw_address, "192.168.1.1");
    setText(config.wg_public_key, "");
    setText(config.wg_private_key, "");

    setText(config.http_username, "admin");
    setText(config.http_password, factoryPassword);

    config.gnss_enable = false;
    config.gnss_tcp_port = 8080;
    setText(config.gnss_tcp_host, "192.168.0.1");
    memset(config.gnss_at_command, 0, sizeof(config.gnss_at_command));

    config.reset_timeout = 0;

    setSensor(config.sensor[0], false, 0, 2, SENSOR_TEMPERATURE, "Temperature", "\302\260C");
    setSensor(config.sensor[1], false, 0, 2, SENSOR_HUMIDITY, "Humidity", "%RH");
    setSensor(config.sensor[2], false, 0, 2, SENSOR_PM25, "PM2.5", "\316\274g/m\302\263");
    setSensor(config.sensor[3], false, 0, 2, SENSOR_PM100, "PM10.0", "\316\274g/m\302\263");
    setSensor(config.sensor[4], false, 0, 2, SENSOR_CO2, "CO2", "ppm");
    setSensor(config.sensor[5], false, 0, 2, SENSOR_CH2O, "CH2O", "\316\274g/m\302\263");
    setSensor(config.sensor[6], false, 0, 2, SENSOR_TVOC, "TVOC", "\316\274g/m\302\263");
    setSensor(config.sensor[7], false, 0, 2, SENSOR_PRESSURE, "Pressure", "hPa(mBar)");
    setSensor(config.sensor[8], false, 0, 2, SENSOR_RAIN, "Rain", "mm.", 0.2F);
    setSensor(config.sensor[9], false, 0, 2, SENSOR_WIND_SPD, "Wind Speed", "kPh");

#if (CORE_DEBUG_LEVEL > 0)
#ifdef ARDUINO_USB_CDC_ON_BOOT
    config.uart0_enable = false;
    config.uart0_baudrate = 115200;
    config.uart0_rx_gpio = -1;
    config.uart0_tx_gpio = -1;
    config.uart0_rts_gpio = -1;
#else
    config.uart0_enable = true;
    config.uart0_baudrate = 115200;
    config.uart0_rx_gpio = 20;
    config.uart0_tx_gpio = 21;
    config.uart0_rts_gpio = -1;
#endif
#else
    config.uart0_enable = false;
    config.uart0_baudrate = 9600;
    config.uart0_rx_gpio = 3;
    config.uart0_tx_gpio = 1;
    config.uart0_rts_gpio = -1;
#endif

    config.uart1_enable = false;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 18;
    config.uart1_tx_gpio = 19;
    config.uart1_rts_gpio = -1;

    config.uart2_enable = false;
    config.uart2_baudrate = 9600;
    config.uart2_rx_gpio = -1;
    config.uart2_tx_gpio = -1;

    config.modbus_enable = false;
    config.modbus_de_gpio = -1;
    config.modbus_address = 0;
    config.modbus_channel = 0;

    config.onewire_enable = false;
    config.onewire_gpio = -1;

    config.pwr_en = false;
    config.pwr_mode = MODE_A;        // A=Continue,B=Wait for receive,C=Send and sleep
    config.pwr_sleep_interval = 600; // sec
    config.pwr_stanby_delay = 60;   // sec
    config.pwr_sleep_activate = ACTIVATE_TRACKER | ACTIVATE_WIFI;
    config.pwr_gpio = -1;
    config.pwr_active = 1;

    for (int i = 0; i < 5; i++)
    {
        config.trk_tlm_avg[i] = false;
        config.trk_tlm_sensor[i] = 0;
        config.trk_tlm_precision[i] = 0;
        config.trk_tlm_offset[i] = 0;
        memset(config.trk_tlm_UNIT[i], 0, 8);
        memset(config.trk_tlm_PARM[i], 0, 10);
        config.trk_tlm_EQNS[i][0] = 0; // a av2 + bv + c
        config.trk_tlm_EQNS[i][1] = 1; // b
        config.trk_tlm_EQNS[i][2] = 0; // c
    }

    for (int i = 0; i < 5; i++)
    {
        config.digi_tlm_avg[i] = false;
        config.digi_tlm_sensor[i] = 0;
        config.digi_tlm_precision[i] = 0;
        config.digi_tlm_offset[i] = 0;
        memset(config.digi_tlm_UNIT[i], 0, 8);
        memset(config.digi_tlm_PARM[i], 0, 10);
        config.digi_tlm_EQNS[i][0] = 0; // a av2 + bv + c
        config.digi_tlm_EQNS[i][1] = 1; // b
        config.digi_tlm_EQNS[i][2] = 0; // c
    }

    for (int i = 0; i < 5; i++)
    {
        config.igate_tlm_avg[i] = false;
        config.igate_tlm_sensor[i] = 0;
        config.igate_tlm_precision[i] = 0;
        config.igate_tlm_offset[i] = 0;
        memset(config.igate_tlm_UNIT[i], 0, 8);
        memset(config.igate_tlm_PARM[i], 0, 10);
        config.igate_tlm_EQNS[i][0] = 0; // a av2 + bv + c
        config.igate_tlm_EQNS[i][1] = 1; // b
        config.igate_tlm_EQNS[i][2] = 0; // c
    }

    for (int i = 0; i < WX_SENSOR_NUM; i++)
    {
        config.wx_sensor_enable[i] = false;
        config.wx_sensor_avg[i] = true;
        config.wx_sensor_ch[i] = 0;
    }

#ifdef OLED
    config.i2c_enable = true; // For the display.
#else
    config.i2c_enable = false;
#endif
    config.i2c_sda_pin = -1;
    config.i2c_sck_pin = -1;

    config.i2c_freq = 400000;
    config.i2c1_enable = false;
    config.i2c1_sda_pin = -1;
    config.i2c1_sck_pin = -1;
    config.i2c1_freq = 100000;

#ifdef BLUETOOTH
    config.at_cmd_bluetooth = true;
#else
    config.at_cmd_bluetooth = false;
#endif
#ifdef MQTT
    config.at_cmd_mqtt = true;
#else
    config.at_cmd_mqtt = false;
#endif
    config.message_commands = fw::CommandMode::Off;
    config.at_cmd_uart = 0;

    config.msg_enable = true;
    config.msg_encrypt = false;
    config.msg_rf = true;
    config.msg_inet = true;
    config.msg_retry = 3;
    config.msg_interval = 30; // second
    config.msg_path = 9;
    setText(config.msg_key, "8EC8233E91D59B0164C24E771BA66307");
    setText(config.msg_mycall, "NOCALL");

    config.counter0_enable = false;
    config.counter0_active = 0;
    config.counter0_gpio = -1;

    config.counter1_enable = false;
    config.counter1_active = 0;
    config.counter1_gpio = -1;

    config.ext_tnc_enable = false;
    config.ext_tnc_channel = 0;
    config.ext_tnc_mode = 2;

    setText(config.path[0], "TRACE2-2");
    setText(config.path[1], "WIDE1-1");
    setText(config.path[2], "WIDE1-1,WIDE2-1");
    setText(config.path[3], "RFONLY");

    config.log = 0;
#ifdef MQTT
    config.en_mqtt = false;
    setText(config.mqtt_host, "mqtt.nakhonthai.net");
    char strCID[13];
    uint64_t chipid = ESP.getEfuseMac();
    sprintf(strCID, "%04X%08X", (uint16_t)(chipid >> 32), (uint32_t)chipid);
    sprintf(config.mqtt_topic, "/%s/TX", strCID);
    sprintf(config.mqtt_subscribe, "/%s/RX", strCID);
    config.mqtt_user[0] = 0;
    config.mqtt_pass[0] = 0;
    config.mqtt_port = 1883;
#endif

#ifdef PPPOS
    config.ppp_enable = false;
    setText(config.ppp_apn, "internet");
    setText(config.ppp_pin, "0000");
    config.ppp_serial = 1;
    config.ppp_serial_baudrate = 921600;
    config.ppp_rx_gpio = -1;
    config.ppp_tx_gpio = -1;
    config.ppp_rst_gpio = -1;
    config.ppp_rts_gpio = -1;
    config.ppp_rst_active = 0;
    config.ppp_dtr_gpio = -1;
    config.ppp_cts_gpio = -1;
    config.ppp_ri_gpio = -1;
    config.ppp_rst_delay = 1000;
    config.ppp_pwr_gpio = -1;
    config.ppp_pwr_active = 1;
    config.ppp_napt = true;
#endif

    config.trk_mice_type = 7;
    config.trk_tlm_interval = 0;
    config.digi_tlm_interval = 0;
    config.igate_tlm_interval = 0;
    setText(config.host_name, "ESP32APRS_LoRa");

    setBoardDefaults(config);
}
