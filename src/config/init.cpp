#include "main.h"
#include "board/pmu_pins.h"
#include "board/t_beam_1w_pins.h"


// Non-ASCII unit labels below are UTF-8 bytes, as stored in the configuration.
void defaultConfig()
{
    config.synctime = true;
    config.timeZone = 7;
    config.tx_timeslot = 2000; // ms

    config.wifi_mode = WIFI_AP_STA_FIX;
    config.wifi_power = 44; // WIFI_POWER_11dBm
    config.wifi_ap_ch = 6;
    config.wifi_sta[0].enable = true;
    sprintf(config.wifi_sta[0].wifi_ssid, "APRSTH");
    sprintf(config.wifi_sta[0].wifi_pass, "aprsthnetwork");
    for (int i = 1; i < 5; i++)
    {
        config.wifi_sta[i].enable = false;
        config.wifi_sta[i].wifi_ssid[0] = 0;
        config.wifi_sta[i].wifi_pass[0] = 0;
    }
    sprintf(config.wifi_ap_ssid, "ESP32APRS_LoRa");
    sprintf(config.wifi_ap_pass, "aprsthnetwork");

    // Blutooth
#ifdef BLUETOOTH
    config.bt_slave = false;
    config.bt_master = false;
    config.bt_mode = 1; // 0-None,1-TNC2RAW,2-KISS
    config.bt_power = 3;
    sprintf(config.bt_name, "ESP32APRS_LoRa");
    config.bt_pin = 0;
#if !defined(CONFIG_IDF_TARGET_ESP32)
    // Bluetooth BLE
    sprintf(config.bt_uuid, "00000001-ba2a-46c9-ae49-01b0961f68bb");
    sprintf(config.bt_uuid_rx, "00000002-ba2a-46c9-ae49-01b0961f68bb");
    sprintf(config.bt_uuid_tx, "00000003-ba2a-46c9-ae49-01b0961f68bb");
#endif
#endif

    //--RF Module
    config.rf_en = false;
    config.rf_type = RF_SX1262;
    config.rf_freq = 433.775;
    config.rf_freq_offset = 0; // Hz
    config.rf_bw = 125.0;
    config.rf_sf = 12;
    config.rf_cr = 5;
    config.rf_sync = 0x12;
    config.rf_power = 10;
    config.rf_pa = 0;
    config.rf_max_power = 22;
    config.rf_preamable = 8;
    config.rf_lna = 1;
    config.rf_lna_ext = 0;
    config.rf_mode = 1;
    config.rf_ax25 = true;
    config.rf_br = 9.7;
    config.rf_dio2_gpio = -1;
    config.rf_shaping = 0x02;  // RADIOLIB_SHAPING_0_5;
    config.rf_encoding = 0x00; // RADIOLIB_ENCODING_NRZ;
    config.rf_rx_boost = true;
    config.rf_cad = true;
#ifdef RF2
    config.rf1_cad = true;
    config.rf1_lna_ext = 0;
    config.rf1_pa = 0;
    config.rf1_max_power = 30;
#endif

#ifdef NAWS4
    config.rf_en = true;
    config.rf_type = RF_SX1278;
    config.rf_freq = 433.775;
    config.rf_freq_offset = 2500; // Hz
    config.rf_bw = 125.0;
    config.rf_sf = 12;
    config.rf_cr = 5;
    config.rf_sync = 0x12;
    config.rf_power = 20;
    config.rf_preamable = 8;
    config.rf_lna = 1;
    config.rf_mode = 1;
    config.rf_ax25 = true;
    config.rf_br = 9.7;
    config.rf_shaping = 0x02;  // RADIOLIB_SHAPING_0_5;
    config.rf_encoding = 0x00; // RADIOLIB_ENCODING_NRZ;
    config.rf_rx_boost = false;

    config.rf1_en = true;
    config.rf1_type = RF_SX1278;
    config.rf1_freq = 144.410;
    config.rf1_freq_offset = 1300;
    config.rf1_bw = 10.4F;
    config.rf1_sf = 8;
    config.rf1_cr = 5;
    config.rf1_power = 20;
    config.rf1_sync = 0x12;
    config.rf1_power = 20;
    config.rf1_preamable = 8;
    config.rf1_lna = 1;
    config.rf1_mode = 1;
    config.rf1_ax25 = true;
    config.rf1_br = 9.7;
    config.rf1_shaping = 0x02;  // RADIOLIB_SHAPING_0_5;
    config.rf1_encoding = 0x00; // RADIOLIB_ENCODING_NRZ;
    config.rf1_rx_boost = false;
    config.rf1_cad = true;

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
    sprintf(config.igate_mycall, "NOCALL");
    sprintf(config.igate_host, "aprs.nakhonthai.net");
    // memset(config.aprs_passcode, 0, sizeof(config.aprs_passcode));
    sprintf(config.igate_moniCall, "%s-%d", config.igate_mycall, config.igate_ssid);
    sprintf(config.igate_filter, "m/10");
    //--Position
    config.igate_gps = false;
    config.igate_lat = 13.7555;
    config.igate_lon = 100.4930;
    config.igate_alt = 0;
    config.igate_interval = 600;
    sprintf(config.igate_symbol, "Lz");
    memset(config.igate_object, 0, sizeof(config.igate_object));
    memset(config.igate_phg, 0, sizeof(config.igate_phg));
    config.igate_path = 8;
    sprintf(config.igate_comment, "");
    sprintf(config.igate_status, "https://github.com/nakhonthai/ESP32APRS_LoRa");
    config.igate_sts_interval = 1800;

    // DIGI REPEATER
    config.digi_en = false;
    config.digi_auto = false;
    config.digi_loc2rf = true;
    config.digi_loc2inet = false;
    config.digi_ssid = 3;
    config.digi_timestamp = false;
    sprintf(config.digi_mycall, "NOCALL");
    config.digi_path = 8;
    //--Position
    config.digi_gps = false;
    config.digi_lat = 13.7555;
    config.digi_lon = 100.4930;
    config.digi_alt = 0;
    config.digi_interval = 600;
    config.igate_timestamp = false;
    config.digi_delay = 0;
    config.digiFilter = FILTER_OBJECT | FILTER_ITEM | FILTER_MESSAGE | FILTER_MICE | FILTER_POSITION | FILTER_WX;

    sprintf(config.digi_symbol, "L#");
    memset(config.digi_phg, 0, sizeof(config.digi_phg));
    sprintf(config.digi_comment, "");
    sprintf(config.digi_status, "https://github.com/nakhonthai/ESP32APRS_LoRa");
    config.digi_sts_interval = 1800;

    // Tracker
    config.trk_en = false;
    config.trk_loc2rf = true;
    config.trk_loc2inet = false;
    config.trk_rssi = false;
    config.trk_sat = false;
    config.trk_dx = false;
    config.trk_ssid = 7;
    config.trk_timestamp = false;
    sprintf(config.trk_mycall, "NOCALL");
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

    sprintf(config.trk_symbol, "/[");
    sprintf(config.trk_symmove, "/>");
    sprintf(config.trk_symstop, "\\>");
    // sprintf(config.trk_btext, "");
    sprintf(config.trk_mycall, "NOCALL");
    sprintf(config.trk_comment, "");
    memset(config.trk_item, 0, sizeof(config.trk_item));
    sprintf(config.trk_status, "https://github.com/nakhonthai/ESP32APRS_LoRa");
    config.trk_sts_interval = 1800;

    // WX
    config.wx_en = false;
    config.wx_2rf = true;
    config.wx_2inet = true;
    // config.wx_channel = 0;
    config.wx_ssid = 13;
    sprintf(config.wx_mycall, "NOCALL");
    config.wx_path = 8;
    sprintf(config.wx_comment, "WX MODE");
    memset(config.wx_object, 0, sizeof(config.wx_object));

    // Telemetry_0
    config.tlm0_en = false;
    config.tlm0_2rf = true;
    config.tlm0_2inet = true;
    config.tlm0_ssid = 0;
    sprintf(config.tlm0_mycall, "NOCALL");
    config.tlm0_path = 0;
    config.tlm0_data_interval = 600;
    config.tlm0_info_interval = 3600;
    sprintf(config.tlm0_PARM[0], "RF->INET");
    sprintf(config.tlm0_PARM[1], "INET->RF");
    sprintf(config.tlm0_PARM[2], "Repeater");
    sprintf(config.tlm0_PARM[3], "AllCount");
    sprintf(config.tlm0_PARM[4], "AllDrop");
    sprintf(config.tlm0_PARM[5], "IGATE");
    sprintf(config.tlm0_PARM[6], "DIGI");
    sprintf(config.tlm0_PARM[7], "WX");
    sprintf(config.tlm0_PARM[8], "SAT");
    sprintf(config.tlm0_PARM[9], "INET");
    sprintf(config.tlm0_PARM[10], "VPN");
    sprintf(config.tlm0_PARM[11], "4G");
    sprintf(config.tlm0_PARM[12], "MQTT");

    for (int i = 0; i < 5; i++)
    {
        sprintf(config.tlm0_UNIT[i], "Pkts");
        config.tlm0_EQNS[i][0] = 0; // a av2 + bv + c
        config.tlm0_EQNS[i][1] = 1; // b
        config.tlm0_EQNS[i][2] = 0; // c
    }
    sprintf(config.tlm0_UNIT[5], "En");
    sprintf(config.tlm0_UNIT[6], "En");
    sprintf(config.tlm0_UNIT[7], "En");
    sprintf(config.tlm0_UNIT[8], "En");
    sprintf(config.tlm0_UNIT[9], "ON");
    sprintf(config.tlm0_UNIT[10], "ON");
    sprintf(config.tlm0_UNIT[11], "ON");
    sprintf(config.tlm0_UNIT[12], "ON");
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
    sprintf(config.tlm0_comment, "SYSTEM STATUS");

    //--Position
    config.wx_gps = false;
    config.wx_lat = 13.7555;
    config.wx_lon = 100.4930;
    config.wx_alt = 0;
    config.wx_interval = 600;
    config.wx_flage = 0;
    // memset(config.wx_type, 0, sizeof(config.wx_type));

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
    sprintf(config.ntp_host, "ntp.nakhonthai.net");

    sprintf(config.path[0], "WIDE1-1");
    sprintf(config.path[1], "WIDE1-1,WIDE2-1");
    sprintf(config.path[2], "TRACK3-3");
    sprintf(config.path[3], "RS0ISS");

    // VPN Wireguard
    config.vpn = false;
    config.wg_port = 51820;
    sprintf(config.wg_peer_address, "vpn.nakhonthai.net");
    sprintf(config.wg_local_address, "192.168.1.2");
    sprintf(config.wg_netmask_address, "255.255.255.0");
    sprintf(config.wg_gw_address, "192.168.1.1");
    sprintf(config.wg_public_key, "");
    sprintf(config.wg_private_key, "");

    sprintf(config.http_username, "admin");
    sprintf(config.http_password, "admin");

    // config.gnss_baudrate = 9600;
    config.gnss_enable = false;
    // config.gnss_tx_gpio = 19;
    // config.gnss_rx_gpio = 18;
    // config.gnss_pps_gpio = -1;
    config.gnss_tcp_port = 8080;
    sprintf(config.gnss_tcp_host, "192.168.0.1");
    memset(config.gnss_at_command, 0, sizeof(config.gnss_at_command));

    config.reset_timeout = 0;
    config.at_cmd_mqtt = true;
    config.at_cmd_msg = true;
    config.at_cmd_bluetooth = true;
    config.at_cmd_uart = 4;

    config.sensor[0].enable = false;
    config.sensor[0].port = 0;
    config.sensor[0].address = 2;
    config.sensor[0].samplerate = 10;
    config.sensor[0].averagerate = 600;
    config.sensor[0].eqns[0] = 0; // a
    config.sensor[0].eqns[1] = 1; // b
    config.sensor[0].eqns[2] = 0; // c
    config.sensor[0].type = SENSOR_TEMPERATURE;
    sprintf(config.sensor[0].parm, "Temperature");
    sprintf(config.sensor[0].unit, "\302\260C");

    config.sensor[1].enable = false;
    config.sensor[1].port = 0;
    config.sensor[1].address = 2;
    config.sensor[1].samplerate = 10;
    config.sensor[1].averagerate = 600;
    config.sensor[1].eqns[0] = 0; // a
    config.sensor[1].eqns[1] = 1; // b
    config.sensor[1].eqns[2] = 0; // c
    config.sensor[1].type = SENSOR_HUMIDITY;
    sprintf(config.sensor[1].parm, "Humidity");
    sprintf(config.sensor[1].unit, "%%RH");

    config.sensor[2].enable = false;
    config.sensor[2].port = 0;
    config.sensor[2].address = 2;
    config.sensor[2].samplerate = 10;
    config.sensor[2].averagerate = 600;
    config.sensor[2].eqns[0] = 0; // a
    config.sensor[2].eqns[1] = 1; // b
    config.sensor[2].eqns[2] = 0; // c
    config.sensor[2].type = SENSOR_PM25;
    sprintf(config.sensor[2].parm, "PM2.5");
    sprintf(config.sensor[2].unit, "\316\274g/m\302\263");

    config.sensor[3].enable = false;
    config.sensor[3].port = 0;
    config.sensor[3].address = 2;
    config.sensor[3].samplerate = 10;
    config.sensor[3].averagerate = 600;
    config.sensor[3].eqns[0] = 0; // a
    config.sensor[3].eqns[1] = 1; // b
    config.sensor[3].eqns[2] = 0; // c
    config.sensor[3].type = SENSOR_PM100;
    sprintf(config.sensor[3].parm, "PM10.0");
    sprintf(config.sensor[3].unit, "\316\274g/m\302\263");

    config.sensor[4].enable = false;
    config.sensor[4].port = 0;
    config.sensor[4].address = 2;
    config.sensor[4].samplerate = 10;
    config.sensor[4].averagerate = 600;
    config.sensor[4].eqns[0] = 0; // a
    config.sensor[4].eqns[1] = 1; // b
    config.sensor[4].eqns[2] = 0; // c
    config.sensor[4].type = SENSOR_CO2;
    sprintf(config.sensor[4].parm, "CO2");
    sprintf(config.sensor[4].unit, "ppm");

    config.sensor[5].enable = false;
    config.sensor[5].port = 0;
    config.sensor[5].address = 2;
    config.sensor[5].samplerate = 10;
    config.sensor[5].averagerate = 600;
    config.sensor[5].eqns[0] = 0; // a
    config.sensor[5].eqns[1] = 1; // b
    config.sensor[5].eqns[2] = 0; // c
    config.sensor[5].type = SENSOR_CH2O;
    sprintf(config.sensor[5].parm, "CH2O");
    sprintf(config.sensor[5].unit, "\316\274g/m\302\263");

    config.sensor[6].enable = false;
    config.sensor[6].port = 0;
    config.sensor[6].address = 2;
    config.sensor[6].samplerate = 10;
    config.sensor[6].averagerate = 600;
    config.sensor[6].eqns[0] = 0; // a
    config.sensor[6].eqns[1] = 1; // b
    config.sensor[6].eqns[2] = 0; // c
    config.sensor[6].type = SENSOR_TVOC;
    sprintf(config.sensor[6].parm, "TVOC");
    sprintf(config.sensor[6].unit, "\316\274g/m\302\263");

    config.sensor[7].enable = false;
    config.sensor[7].port = 0;
    config.sensor[7].address = 2;
    config.sensor[7].samplerate = 10;
    config.sensor[7].averagerate = 600;
    config.sensor[7].eqns[0] = 0; // a
    config.sensor[7].eqns[1] = 1; // b
    config.sensor[7].eqns[2] = 0; // c
    config.sensor[7].type = SENSOR_PRESSURE;
    sprintf(config.sensor[7].parm, "Pressure");
    sprintf(config.sensor[7].unit, "hPa(mBar)");

    config.sensor[8].enable = false;
    config.sensor[8].port = 0;
    config.sensor[8].address = 2;
    config.sensor[8].samplerate = 10;
    config.sensor[8].averagerate = 600;
    config.sensor[8].eqns[0] = 0;   // a
    config.sensor[8].eqns[1] = 0.2; // b
    config.sensor[8].eqns[2] = 0;   // c
    config.sensor[8].type = SENSOR_RAIN;
    sprintf(config.sensor[8].parm, "Rain");
    sprintf(config.sensor[8].unit, "mm.");

    config.sensor[9].enable = false;
    config.sensor[9].port = 0;
    config.sensor[9].address = 2;
    config.sensor[9].samplerate = 10;
    config.sensor[9].averagerate = 600;
    config.sensor[9].eqns[0] = 0; // a
    config.sensor[9].eqns[1] = 1; // b
    config.sensor[9].eqns[2] = 0; // c
    config.sensor[9].type = SENSOR_WIND_SPD;
    sprintf(config.sensor[9].parm, "Wind Speed");
    sprintf(config.sensor[9].unit, "kPh");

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
    // config.uart2_rts_gpio = -1;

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

    // #ifdef OLED
    //     config.i2c_enable = true;
    //     config.i2c_sda_pin = -1;
    //     config.i2c_sck_pin = -1;
    // #else
    config.i2c_enable = false;
    config.i2c_sda_pin = -1;
    config.i2c_sck_pin = -1;
    // #endif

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
    config.at_cmd_msg = true;
    config.at_cmd_uart = 0;

    config.msg_enable = true;
    config.msg_encrypt = false;
    config.msg_rf = true;
    config.msg_inet = true;
    config.msg_retry = 3;
    config.msg_interval = 30; // second
    config.msg_path = 9;
    sprintf(config.msg_key, "8EC8233E91D59B0164C24E771BA66307");
    sprintf(config.msg_mycall, "NOCALL");

#ifdef TTGO_LORA32_V1
    config.rf_en = true;
    config.rf_type = RF_SX1276;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = -1; // HPDIO1->33
    config.rf_reset_gpio = 14;
    config.rf_dio0_gpio = 26;
    config.rf_nss_gpio = 18;
    config.rf_sclk_gpio = 5;
    config.rf_miso_gpio = 19;
    config.rf_mosi_gpio = 27;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_reset_active = 0;
    config.rf_nss_active = 0;
    config.uart0_rx_gpio = 3;
    config.uart0_tx_gpio = 1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 4;
    config.i2c_sck_pin = 15;
    config.pwr_gpio = -1;
    config.pwr_active = 0;
#elif defined(TTGO_T1)
    config.rf_en = true;
    config.rf_type = RF_SX1278;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = -1; // HPDIO1->33
    config.rf_reset_gpio = 26;
    config.rf_dio0_gpio = 25;
    config.rf_nss_gpio = 27;
    config.rf_sclk_gpio = 14;
    config.rf_miso_gpio = 2;
    config.rf_mosi_gpio = 15;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_reset_active = 0;
    config.rf_nss_active = 0;
    config.uart0_rx_gpio = 3;
    config.uart0_tx_gpio = 1;
    config.uart1_rx_gpio = 32;
    config.uart1_tx_gpio = 33;
    config.i2c_enable = true;
    config.i2c_sda_pin = 22;
    config.i2c_sck_pin = 21;
    config.pwr_gpio = -1;
    config.pwr_active = 0;
#elif defined(TTGO_LORA32_V1_6)
    config.rf_en = true;
    config.rf_type = RF_SX1276;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 33; // HPDIO1->33
    config.rf_dio2_gpio = 32; // HPDIO2->32
    config.rf_reset_gpio = 23;
    config.rf_dio0_gpio = 26;
    config.rf_nss_gpio = 18;
    config.rf_sclk_gpio = 5;
    config.rf_miso_gpio = 19;
    config.rf_mosi_gpio = 27;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_reset_active = 0;
    config.rf_nss_active = 0;
    config.uart0_rx_gpio = 3;
    config.uart0_tx_gpio = 1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 21;
    config.i2c_sck_pin = 22;
    config.pwr_gpio = -1;
    config.pwr_active = 0;
#elif defined(TTGO_LORA32_V21)
    config.rf_en = true;
    config.rf_type = RF_SX1278;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio0_gpio = 26;
    config.rf_dio1_gpio = 33; // HPDIO1->33
    config.rf_dio2_gpio = 32; // HPDIO2->32
    config.rf_reset_gpio = 23;
    config.rf_nss_gpio = 18;
    config.rf_sclk_gpio = 5;
    config.rf_miso_gpio = 19;
    config.rf_mosi_gpio = 27;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_reset_active = 0;
    config.rf_nss_active = 0;
    config.uart0_rx_gpio = 3;
    config.uart0_tx_gpio = 1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 21;
    config.i2c_sck_pin = 22;
    config.pwr_gpio = -1;
    config.pwr_active = 0;
#elif defined(LORA_TRACKER)
    config.rf_en = true;
    config.rf_type = RF_SX1262;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 3;
    config.rf_reset_gpio = 5;
    config.rf_dio0_gpio = 4;
    config.rf_nss_gpio = 8;
    config.rf_sclk_gpio = 10;
    config.rf_miso_gpio = 6;
    config.rf_mosi_gpio = 7;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_reset_active = 0;
    config.rf_nss_active = 0;
    config.pwr_gpio = 2;
    config.pwr_active = 0;
    config.oled_enable = false;
    config.i2c_enable = false;
    config.i2c_sda_pin = 21;
    config.i2c_sck_pin = 20;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 19;
    config.uart1_tx_gpio = -1;
    config.uart1_rts_gpio = -1;
    config.uart0_enable = false;
    config.trk_gps = true;
    sprintf(config.wifi_ap_ssid, "LoRaTracker");
    config.sensor[0].enable = true;
    config.sensor[0].port = 2;
    config.sensor[0].address = 0;
    config.sensor[0].samplerate = 10;
    config.sensor[0].averagerate = 600;
    config.sensor[0].eqns[0] = 0;        // a
    config.sensor[0].eqns[1] = 0.00768F; // b
    config.sensor[0].eqns[2] = 0;        // c
    config.sensor[0].type = 27;
    sprintf(config.sensor[0].parm, "Battery");
    sprintf(config.sensor[0].unit, "V");

    config.sensor[1].enable = true;
    config.sensor[1].port = 18;
    config.sensor[1].address = 0;
    config.sensor[1].samplerate = 10;
    config.sensor[1].averagerate = 600;
    config.sensor[1].eqns[0] = 0; // a
    config.sensor[1].eqns[1] = 1; // b
    config.sensor[1].eqns[2] = 0; // c
    config.sensor[1].type = 25;
    sprintf(config.sensor[1].parm, "Satellite");
    config.sensor[1].unit[0] = 0;

    config.trk_interval = 10;
    config.trk_tlm_avg[0] = false;
    config.trk_tlm_sensor[0] = 1;
    config.trk_tlm_precision[0] = 2;
    config.trk_tlm_offset[0] = 0;
    sprintf(config.trk_tlm_UNIT[0], "V");
    sprintf(config.trk_tlm_PARM[0], "BAT");
    config.trk_tlm_EQNS[0][0] = 0;    // a av2 + bv + c
    config.trk_tlm_EQNS[0][1] = 0.01; // b
    config.trk_tlm_EQNS[0][2] = 0;    // c

    config.trk_tlm_avg[1] = false;
    config.trk_tlm_sensor[1] = 2;
    config.trk_tlm_precision[1] = 0;
    config.trk_tlm_offset[1] = 0;
    sprintf(config.trk_tlm_UNIT[1], "");
    sprintf(config.trk_tlm_PARM[1], "SAT");
    config.trk_tlm_EQNS[1][0] = 0; // a av2 + bv + c
    config.trk_tlm_EQNS[1][1] = 1; // b
    config.trk_tlm_EQNS[1][2] = 0; // c
    char strCID[13];
    uint64_t chipid = ESP.getEfuseMac();
    sprintf(strCID, "0%03X", (uint16_t)(chipid >> 28) & 0x000FFFFF);
    sprintf(config.igate_mycall, "%s", strCID);
    sprintf(config.trk_mycall, "%s", strCID);
    sprintf(config.digi_mycall, "%s", strCID);
    sprintf(config.msg_mycall, "%s", strCID);
    sprintf(config.tlm0_mycall, "%s", strCID);
    sprintf(config.wx_mycall, "%s", strCID);
#elif defined(HT_CT62)
    config.rf_en = true;
    config.rf_type = RF_SX1262;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 3;
    config.rf_reset_gpio = 5;
    config.rf_dio0_gpio = 4;
    config.rf_nss_gpio = 8;
    config.rf_sclk_gpio = 10;
    config.rf_miso_gpio = 6;
    config.rf_mosi_gpio = 7;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_reset_active = 0;
    config.rf_nss_active = 0;
    config.pwr_gpio = -1;
    config.pwr_active = 1;
    config.oled_enable = false;
    config.i2c_enable = false;
    config.i2c_sda_pin = -1;
    config.i2c_sck_pin = -1;
#elif defined(ESP32C3_MINI)
    config.rf_en = false;
    config.rf_type = RF_SX1268;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = -1;
    config.rf_reset_gpio = -1;
    config.rf_dio0_gpio = 7;
    config.rf_nss_gpio = 1;
    config.rf_sclk_gpio = 10;
    config.rf_miso_gpio = 4;
    config.rf_mosi_gpio = 3;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_reset_active = 0;
    config.rf_nss_active = 0;
    config.uart0_rx_gpio = 20;
    config.uart0_tx_gpio = 21;
    config.i2c_enable = true;
    config.i2c_sda_pin = 5;
    config.i2c_sck_pin = 6;
    config.pwr_gpio = 8;
    config.pwr_active = 0;
#elif defined(ESP32_C6_DEVKIT)
    config.rf_en = true;
    config.rf_type = RF_SX1262;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 3;
    config.rf_reset_gpio = 5;
    config.rf_dio0_gpio = 4;
    config.rf_nss_gpio = 8;
    config.rf_sclk_gpio = 10;
    config.rf_miso_gpio = 6;
    config.rf_mosi_gpio = 7;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_reset_active = 0;
    config.rf_nss_active = 0;
    config.pwr_gpio = -1;
    config.pwr_active = 1;
#elif defined(ESP32_DIY_LoRa_GPS)
    config.rf_en = true;
    config.rf_type = RF_SX1278;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 33; // HPDIO1->33
    config.rf_reset_gpio = 14;
    config.rf_dio0_gpio = 26;
    config.rf_nss_gpio = 18;
    config.rf_sclk_gpio = 5;
    config.rf_miso_gpio = 19;
    config.rf_mosi_gpio = 27;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    config.uart0_rx_gpio = 3;
    config.uart0_tx_gpio = 1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 4;
    config.i2c_sck_pin = 15;
    config.pwr_gpio = 21;
    config.pwr_active = 0;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 12;
    config.uart1_tx_gpio = -1;
    config.uart1_rts_gpio = -1;
#elif defined(TTGO_T_Beam_V1_2)
    config.rf_en = true;
    config.rf_type = RF_SX1278;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = -1;
    config.rf_reset_gpio = 23;
    config.rf_dio0_gpio = 26;
    config.rf_nss_gpio = 18;
    config.rf_sclk_gpio = 5;
    config.rf_miso_gpio = 19;
    config.rf_mosi_gpio = 27;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    // config.gnss_enable = true;
    // config.gnss_channel = 2;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 34;
    config.uart1_tx_gpio = 12;
    config.uart1_rts_gpio = -1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 13;
    config.i2c_sck_pin = 14;
    config.i2c1_enable = true;
    config.i2c1_sda_pin = PMU_I2C_SDA;
    config.i2c1_sck_pin = PMU_I2C_SCL;
    config.at_cmd_msg = true;
    config.at_cmd_uart = 2;
#elif defined(T_BEAM_S3_SUPREME)
    config.rf_en = true;
    config.rf_type = RF_SX1262;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 1;
    config.rf_reset_gpio = 5;
    config.rf_dio0_gpio = 4;
    config.rf_nss_gpio = 10;
    config.rf_sclk_gpio = 12;
    config.rf_miso_gpio = 13;
    config.rf_mosi_gpio = 11;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart0_rx_gpio = 3;
    config.uart0_tx_gpio = 1;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 9;
    config.uart1_tx_gpio = 8;
    config.uart1_rts_gpio = -1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 17;
    config.i2c_sck_pin = 18;
    config.i2c1_enable = true;
    config.i2c1_sda_pin = PMU_I2C_SDA;
    config.i2c1_sck_pin = PMU_I2C_SCL;
    config.at_cmd_msg = true;
    config.at_cmd_uart = 4;
#elif defined(T_BEAM_S3_BPF)
    config.rf_en = true;
    config.rf_type = RF_SX1278;
    config.rf_freq = 144.410;
    config.rf_freq_offset = 0;
    config.rf_bw = 10.4F;
    config.rf_sf = 8;
    config.rf_cr = 5;
    config.rf_power = 20;
    config.rf_tx_gpio = -1;
    config.rf_rx_gpio = 39; //T-Beam BPF SX1278 LoRa LNA Control ,set High turn on LNA , RX Mode
    config.rf_dio1_gpio = 21;
    config.rf_reset_gpio = 18;
    config.rf_dio0_gpio = 14;
    config.rf_nss_gpio = 1;
    config.rf_sclk_gpio = 12;
    config.rf_miso_gpio = 13;
    config.rf_mosi_gpio = 11;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart1_enable = false;
    config.uart0_rx_gpio = 44;
    config.uart0_tx_gpio = 43;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 5;
    config.uart1_tx_gpio = 6;
    config.uart1_rts_gpio = -1;
    config.i2c_enable = true;
    config.i2c_sda_pin = PMU_I2C_SDA;
    config.i2c_sck_pin = PMU_I2C_SCL;
    config.i2c1_enable = false;
    config.i2c1_sda_pin = -1;
    config.i2c1_sck_pin = -1;
    config.oled_enable = true;
    config.at_cmd_msg = true;
    config.at_cmd_uart = 4;
#elif defined(T_BEAM_S3_1W)
    namespace pins = fw::board::tbeam1w;
    config.rf_en = true;
    config.rf_type = RF_SX1262;
    // The RX/TX RF path is switched by the SX1262 DIO2; the module Ctrl pin
    // only powers the RX LNA (HIGH in RX, LOW in TX and idle).
    config.rf_tx_gpio = -1;
    config.rf_rx_gpio = pins::radioLna;
    config.rf_dio1_gpio = pins::radioDio1;
    config.rf_reset_gpio = pins::radioReset;
    config.rf_dio0_gpio = pins::radioBusy; // SX1262 BUSY
    config.rf_nss_gpio = pins::radioCs;
    config.rf_sclk_gpio = pins::radioSck;
    config.rf_miso_gpio = pins::radioMiso;
    config.rf_mosi_gpio = pins::radioMosi;
    // SX1262 drive level; the module PA adds ~12 dBm (22 dBm -> 32 dBm).
    config.rf_power = 10;
    config.rf_pa = 19;
    config.rf_max_power = 36;
    config.rf_lna = 1;
    config.rf_lna_ext = 15;
    config.rf_tx_active = 0;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart0_enable = false;
    config.uart0_rx_gpio = 44;
    config.uart0_tx_gpio = 43;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 5;
    config.uart1_tx_gpio = 6;
    config.uart1_rts_gpio = -1;
    config.uart2_enable = false;
    config.uart2_rx_gpio = -1;
    config.uart2_tx_gpio = -1;
    // config.uart2_rts_gpio = -1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 8;
    config.i2c_sck_pin = 9;
    config.i2c1_enable = false;
    config.i2c1_sda_pin = -1;
    config.i2c1_sck_pin = -1;
    config.oled_enable = true;
    config.at_cmd_msg = true;
    config.at_cmd_uart = 4;
    config.pwr_gpio = pins::radioPower;
    config.pwr_active = 1;
#elif defined(HELTEC_V3_GPS)
    config.rf_en = true;
    config.rf_type = RF_SX1262;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 14;
    config.rf_reset_gpio = 12;
    config.rf_dio0_gpio = 13;
    config.rf_nss_gpio = 8;
    config.rf_sclk_gpio = 9;
    config.rf_miso_gpio = 11;
    config.rf_mosi_gpio = 10;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    // config.gnss_enable = true;
    // config.gnss_channel = 2;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 19;
    config.uart1_tx_gpio = 20;
    config.uart1_rts_gpio = -1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 17;
    config.i2c_sck_pin = 18;
    config.pwr_gpio = 36;
    config.pwr_active = 0;
    config.at_cmd_msg = true;
    config.at_cmd_uart = 2;
#elif defined(APRS_LORA_HT)
    config.rf_en = true;
    config.rf_type = RF_SX1268;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 45;
    config.rf_reset_gpio = 11;
    config.rf_dio0_gpio = 14;
    config.rf_nss_gpio = 17;
    config.rf_sclk_gpio = 18;
    config.rf_miso_gpio = 8;
    config.rf_mosi_gpio = 10;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 44;
    config.uart1_tx_gpio = 43;
    config.uart1_rts_gpio = -1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 21;
    config.i2c_sck_pin = 47;
    config.pwr_gpio = 41;
    config.pwr_active = 1;
    sprintf(config.wifi_ap_ssid, "LoRa_HT");
    sprintf(config.wifi_ap_pass, "aprsthnetwork");
    config.at_cmd_msg = true;
    config.at_cmd_uart = 4;
    config.rf_power = 10;
    config.rf_pa = 15;
    config.rf_max_power = 30;
    config.rf_lna = 1;
    config.rf_lna_ext = 5;
#elif defined(HELTEC_HTIT_TRACKER)
    config.rf_en = true;
    config.rf_type = RF_SX1262;
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 14;
    config.rf_reset_gpio = 12;
    config.rf_dio0_gpio = 13;
    config.rf_nss_gpio = 8;
    config.rf_sclk_gpio = 9;
    config.rf_miso_gpio = 11;
    config.rf_mosi_gpio = 10;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart1_enable = true;
    config.uart1_baudrate = 115200;
    config.uart1_rx_gpio = 33;
    config.uart1_tx_gpio = 34;
    config.uart1_rts_gpio = -1;
    config.i2c_enable = false;
    config.i2c_sda_pin = -1;
    config.i2c_sck_pin = -1;
    config.pwr_gpio = 3;
    config.pwr_active = 1;
    config.at_cmd_msg = true;
    config.at_cmd_uart = 4;
#elif defined(APRS_LORA_DONGLE)
    config.rf_en = true;
    config.rf_type = RF_SX1278;
#ifdef VHF
    config.rf_freq = 144.410;
    config.rf_freq_offset = 1300;
    config.rf_bw = 10.4F;
    config.rf_sf = 8;
    config.rf_cr = 5;
    config.rf_power = 20;
#endif
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = 14;
    config.rf_reset_gpio = 12;
    config.rf_dio0_gpio = 13;
    config.rf_nss_gpio = 11;
    config.rf_sclk_gpio = 18;
    config.rf_miso_gpio = 8;
    config.rf_mosi_gpio = 10;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart0_enable = true;
    config.uart0_baudrate = 9600;
    config.uart0_rx_gpio = 44;
    config.uart0_tx_gpio = 43;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 4;
    config.uart1_tx_gpio = 5;
    config.uart1_rts_gpio = -1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 21;
    config.i2c_sck_pin = 47;
    config.pwr_gpio = 17;
    config.pwr_active = 1;
    config.at_cmd_msg = true;
    config.at_cmd_uart = 4;
#elif defined(NAWS4)
    config.rf_tx_gpio = -1; // LORA ANTENNA TX ENABLE
    config.rf_rx_gpio = -1;
    config.rf_dio1_gpio = -1;
    config.rf_reset_gpio = 9;
    config.rf_dio0_gpio = 7;
    config.rf_nss_gpio = 17;
    config.rf_sclk_gpio = 11;
    config.rf_miso_gpio = 15;
    config.rf_mosi_gpio = 10;
    config.rf_tx_active = 1;
    config.rf_rx_active = 1;
    config.rf_nss_active = 0;
    config.rf_reset_active = 0;
    config.rf1_tx_gpio = -1; // LORA 2 ANTENNA TX ENABLE
    config.rf1_rx_gpio = -1;
    config.rf1_dio1_gpio = 5;
    config.rf1_reset_gpio = 46;
    config.rf1_dio0_gpio = 6;
    config.rf1_nss_gpio = 16;
    config.rf1_sclk_gpio = 11;
    config.rf1_miso_gpio = 15;
    config.rf1_mosi_gpio = 10;
    config.rf1_tx_active = 1;
    config.rf1_rx_active = 1;
    config.rf1_nss_active = 0;
    config.rf1_reset_active = 0;
    config.gnss_enable = false;
    config.gnss_channel = 3;
    config.uart0_enable = true;
    config.uart0_rx_gpio = 44;
    config.uart0_tx_gpio = 43;
    config.uart1_enable = false;
    config.uart1_baudrate = 115200;
    config.uart1_rx_gpio = 42;
    config.uart1_tx_gpio = 41;
    config.uart1_rts_gpio = -1;
    config.uart2_enable = true;
    config.uart2_baudrate = 9600;
    config.uart2_rx_gpio = 38;
    config.uart2_tx_gpio = -1;
    config.i2c_enable = true;
    config.i2c_sda_pin = 13;
    config.i2c_sck_pin = 14;
    config.i2c1_enable = true;
    config.i2c1_sda_pin = 21;
    config.i2c1_sck_pin = 47;
    config.oled_enable = false;
    //"Sensor":true,15,0,60,600,0,1,0,6,"Temperature","\302\260C",true,15,0,60,600,0,1,0,7,"Humidity","%RH",true,13,118,60,600,0,1,0,8,"Pressure","hPa",true,5,1,60,600,0,0.2,0,11,"Rain","mm",true,6,2,60,600,0,0.06,0,9,"WindSpeed","kPh",true,29,0,60,600,0,0.00271,0,10,"WindCourse","\302\260",true,29,1,10,600,0,0.01412,0,12,"Luminosity","W/m\302\263",true,27,0,60,600,0,1,0,19,"Voltage","V",true,27,0,60,600,0,0.001,0,20,"Current","A",true,29,3,10,600,0,0.00018,0,19,"Voltage","V"]
    config.sensor[0].enable = true;
    config.sensor[0].port = 15;
    config.sensor[0].address = 0;
    config.sensor[0].samplerate = 60;
    config.sensor[0].averagerate = 600;
    config.sensor[0].eqns[0] = 0; // a
    config.sensor[0].eqns[1] = 1; // b
    config.sensor[0].eqns[2] = 0; // c
    config.sensor[0].type = 6;
    sprintf(config.sensor[0].parm, "Temperature");
    sprintf(config.sensor[0].unit, "\302\260C");
    config.sensor[1].enable = true;
    config.sensor[1].port = 15;
    config.sensor[1].address = 1;
    config.sensor[1].samplerate = 60;
    config.sensor[1].averagerate = 600;
    config.sensor[1].eqns[0] = 0; // a
    config.sensor[1].eqns[1] = 1; // b
    config.sensor[1].eqns[2] = 0; // c
    config.sensor[1].type = 7;
    sprintf(config.sensor[1].parm, "Humidity");
    sprintf(config.sensor[1].unit, "%RH");
    config.sensor[2].enable = true;
    config.sensor[2].port = 13;
    config.sensor[2].address = 2;
    config.sensor[2].samplerate = 60;
    config.sensor[2].averagerate = 600;
    config.sensor[2].eqns[0] = 0; // a
    config.sensor[2].eqns[1] = 1; // b
    config.sensor[2].eqns[2] = 0; // c
    config.sensor[2].type = 8;
    sprintf(config.sensor[2].parm, "Pressure");
    sprintf(config.sensor[2].unit, "hPa");
    config.sensor[3].enable = true;
    config.sensor[3].port = 5;
    config.sensor[3].address = 1;
    config.sensor[3].samplerate = 60;
    config.sensor[3].averagerate = 600;
    config.sensor[3].eqns[0] = 0;   // a
    config.sensor[3].eqns[1] = 0.2; // b
    config.sensor[3].eqns[2] = 0;   // c
    config.sensor[3].type = 11;
    sprintf(config.sensor[3].parm, "Rain");
    sprintf(config.sensor[3].unit, "mm");
    config.sensor[4].enable = true; // Davis Anemometer PN#6410
    config.sensor[4].port = 6;
    config.sensor[4].address = 2;
    config.sensor[4].samplerate = 60;
    config.sensor[4].averagerate = 600;
    config.sensor[4].eqns[0] = 0;    // a
    config.sensor[4].eqns[1] = 0.06; // b
    config.sensor[4].eqns[2] = 0;    // c
    config.sensor[4].type = 9;
    sprintf(config.sensor[4].parm, "WindSpeed");
    sprintf(config.sensor[4].unit, "kPh");
    config.sensor[5].enable = true;
    config.sensor[5].port = 29;
    config.sensor[5].address = 0;
    config.sensor[5].samplerate = 60;
    config.sensor[5].averagerate = 600;
    config.sensor[5].eqns[0] = 0;       // a
    config.sensor[5].eqns[1] = 0.00271; // b
    config.sensor[5].eqns[2] = 0;       // c
    config.sensor[5].type = 10;
    sprintf(config.sensor[5].parm, "WindCourse");
    sprintf(config.sensor[5].unit, "\302\260");
    config.sensor[6].enable = true;
    config.sensor[6].port = 29;
    config.sensor[6].address = 1;
    config.sensor[6].samplerate = 60;
    config.sensor[6].averagerate = 600;
    config.sensor[6].eqns[0] = 0;       // a
    config.sensor[6].eqns[1] = 0.01412; // b
    config.sensor[6].eqns[2] = 0;       // c
    config.sensor[6].type = 12;
    sprintf(config.sensor[6].parm, "Luminosity");
    sprintf(config.sensor[6].unit, "W/m\302\263");
    config.sensor[7].enable = true;
    config.sensor[7].port = 27;
    config.sensor[7].address = 0;
    config.sensor[7].samplerate = 60;
    config.sensor[7].averagerate = 600;
    config.sensor[7].eqns[0] = 0; // a
    config.sensor[7].eqns[1] = 1; // b
    config.sensor[7].eqns[2] = 0; // c
    config.sensor[7].type = 19;
    sprintf(config.sensor[7].parm, "Voltage");
    sprintf(config.sensor[7].unit, "V");
    config.sensor[8].enable = true;
    config.sensor[8].port = 27;
    config.sensor[8].address = 0;
    config.sensor[8].samplerate = 60;
    config.sensor[8].averagerate = 600;
    config.sensor[8].eqns[0] = 0; // a
    config.sensor[8].eqns[1] = 1; // b
    config.sensor[8].eqns[2] = 0; // c
    config.sensor[8].type = 20;
    sprintf(config.sensor[8].parm, "Current");
    sprintf(config.sensor[8].unit, "A");
    config.sensor[9].enable = true;
    config.sensor[9].port = 29;
    config.sensor[9].address = 3;
    config.sensor[9].samplerate = 60;
    config.sensor[9].averagerate = 600;
    config.sensor[9].eqns[0] = 0;       // a
    config.sensor[9].eqns[1] = 0.00018; // b
    config.sensor[9].eqns[2] = 0;       // c
    config.sensor[9].type = 19;
    sprintf(config.sensor[9].parm, "Voltage");
    sprintf(config.sensor[9].unit, "V");

#endif

    config.counter0_enable = false;
    config.counter0_active = 0;
    config.counter0_gpio = -1;

    config.counter1_enable = false;
    config.counter1_active = 0;
    config.counter1_gpio = -1;

    config.ext_tnc_enable = false;
    config.ext_tnc_channel = 0;
    config.ext_tnc_mode = 2;

    sprintf(config.path[0], "TRACE2-2");
    sprintf(config.path[1], "WIDE1-1");
    sprintf(config.path[2], "WIDE1-1,WIDE2-1");
    sprintf(config.path[3], "RFONLY");

    config.log = 0;
#ifdef MQTT
    config.en_mqtt = false;
    sprintf(config.mqtt_host, "mqtt.nakhonthai.net");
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
    sprintf(config.ppp_apn, "internet");
    sprintf(config.ppp_pin, "0000");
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
    config.wx_tlm_interval = 0;
    sprintf(config.host_name, "ESP32APRS_LoRa");

#ifdef NAWS4
    config.ppp_enable = true;
    config.ppp_gnss = false;
    config.en_mqtt = true;
    sprintf(config.mqtt_host, "mqtt.nakhonthai.net");
    sprintf(config.mqtt_topic, "/NAWS4/WEATHER/sample");
    sprintf(config.mqtt_subscribe, "/NAWS4/ctl");
    config.mqtt_port = 1883;

    config.ppp_enable = true;
    sprintf(config.ppp_apn, "internet");
    sprintf(config.ppp_pin, "0000");
    config.ppp_serial = 2;
    config.ppp_serial_baudrate = 921600;
    config.ppp_rx_gpio = 42;
    config.ppp_tx_gpio = 41;
    config.ppp_rst_gpio = 8;
    config.ppp_rts_gpio = -1;
    config.ppp_rst_active = 1;
    config.ppp_dtr_gpio = 39;
    config.ppp_cts_gpio = -1;
    config.ppp_ri_gpio = 40;
    config.ppp_rst_delay = 1000;
    config.ppp_pwr_gpio = -1;
    config.ppp_pwr_active = 1;
#endif

#ifdef BUOY
    sprintf(config.wifi_ap_ssid, "CBBT00");
    config.wifi_mode |= WIFI_AP_FIX;
    config.log |= 1;
    config.pwr_gpio = 2;
    config.pwr_active = 1;
    sprintf(config.trk_symbol, "\\N");
    config.trk_gps = true;
    config.trk_loc2rf = true;
    config.trk_loc2inet = true;
    config.trk_smartbeacon = false;
    config.trk_compress = true;
    config.trk_en = true;
    config.trk_sat = false;
    config.trk_dx = false;
    config.trk_path = 2;
    config.trk_ssid = 11;
    config.trk_timestamp = false;
    config.igate_en = true;
    config.aprs_port = 24580;
    sprintf(config.igate_mycall, "CBBT0");
    sprintf(config.trk_mycall, "CBBT0");
    memset(config.trk_item, 0, 10);
    // sprintf(config.trk_item, "BTL0");
    config.trk_comment[0] = 0;
    config.rf_power = 22;
    config.uart1_enable = true;
    config.uart1_baudrate = 9600;
    config.uart1_rx_gpio = 19;
    config.uart1_tx_gpio = 18;
    config.uart1_rts_gpio = -1;
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.rf_en = true;

    config.wifi_sta[1].enable = true;
    sprintf(config.wifi_sta[1].wifi_ssid, "BUOY");
    sprintf(config.wifi_sta[1].wifi_pass, "aprsthnetwork");

    config.sensor[0].enable = true;
    config.sensor[0].port = 2;
    config.sensor[0].address = 1;
    config.sensor[0].samplerate = 10;
    config.sensor[0].averagerate = 60;
    config.sensor[0].eqns[0] = 0; // a
    config.sensor[0].eqns[1] = 1; // b
    config.sensor[0].eqns[2] = 0; // c
    config.sensor[0].type = SENSOR_TEMPERATURE;
    sprintf(config.sensor[0].parm, "Temperature");
    sprintf(config.sensor[0].unit, "\302\260C");

    config.sensor[1].enable = true;
    config.sensor[1].port = 22;
    config.sensor[1].address = 0;
    config.sensor[1].samplerate = 10;
    config.sensor[1].averagerate = 60;
    config.sensor[1].eqns[0] = 0; // a
    config.sensor[1].eqns[1] = 1; // b
    config.sensor[1].eqns[2] = 0; // c
    config.sensor[1].type = SENSOR_BAT_VOLTAGE;
    sprintf(config.sensor[1].parm, "BAT");
    sprintf(config.sensor[1].unit, "V");

    config.trk_tlm_avg[0] = false;
    config.trk_tlm_sensor[0] = 1;
    config.trk_tlm_precision[0] = 2;
    config.trk_tlm_offset[0] = 0;
    sprintf(config.trk_tlm_UNIT[0], "\302\260C");
    sprintf(config.trk_tlm_PARM[0], "TEMP");
    config.trk_tlm_EQNS[0][0] = 0;    // a av2 + bv + c
    config.trk_tlm_EQNS[0][1] = 0.01; // b
    config.trk_tlm_EQNS[0][2] = 0;    // c

    config.trk_tlm_avg[1] = false;
    config.trk_tlm_sensor[1] = 2;
    config.trk_tlm_precision[1] = 2;
    config.trk_tlm_offset[1] = 0;
    sprintf(config.trk_tlm_UNIT[1], "V");
    sprintf(config.trk_tlm_PARM[1], "BAT");
    config.trk_tlm_EQNS[1][0] = 0;    // a av2 + bv + c
    config.trk_tlm_EQNS[1][1] = 0.01; // b
    config.trk_tlm_EQNS[1][2] = 0;    // c
#endif
    // if(strlen(config.trk_item)>3)
    //     sprintf(config.wifi_ap_ssid,"%s",config.trk_item);
    // else
    //     sprintf(config.wifi_ap_ssid,"%s-%d",config.trk_mycall,config.trk_ssid);

    // saveConfiguration("/default.cfg",config);
}
