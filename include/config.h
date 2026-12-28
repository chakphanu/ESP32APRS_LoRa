/*
 Name:		ESP32 APRS Internet Gateway
 Created:	1-Nov-2021 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#pragma once

#include <Arduino.h>
#include "command_mode.h"
#include "core/chip.h"
#include "core/features.h"

// The settings of a feature exist in every build, but the strings of one that this build
// does not have take one byte. Nothing shows, saves or writes them then.
inline constexpr size_t btNameSize = fw::feature::bluetooth ? 20 : 1;
inline constexpr size_t bleUuidSize = fw::feature::bluetooth && !fw::chip::esp32 ? 37 : 1;
inline constexpr size_t apnSize = fw::feature::pppos ? 32 : 1;
inline constexpr size_t simPinSize = fw::feature::pppos ? 8 : 1;
inline constexpr size_t mqttTextSize = fw::feature::mqtt ? 63 : 1;
inline constexpr size_t mqttUserSize = fw::feature::mqtt ? 32 : 1;
inline constexpr size_t syslogServerSize = fw::feature::syslog ? 64 : 1;
#include "radio/chips.h"
#include "sensor.h"

#define COMMENT_SIZE 25
#define STATUS_SIZE 50

#define WX_SENSOR_NUM 26

#define ACTIVATE_OFF 0				// Packet is disable all packet
#define ACTIVATE_TRACKER (1 << 0)	// packet is an object
#define ACTIVATE_IGATE (1 << 1)		// packet is an item
#define ACTIVATE_DIGI (1 << 2)		// packet is a message
#define ACTIVATE_WX (1 << 3)		// packet is WX data
#define ACTIVATE_TELEMETRY (1 << 4) // packet is telemetry
#define ACTIVATE_QUERY (1 << 5)		// packet is a query
#define ACTIVATE_STATUS (1 << 6)	// packet is status
#define ACTIVATE_WIFI (1 << 7)		// packet is wifi
// What clears its bit when it is done. A sleep would wait for a query or a status for ever.
#define ACTIVATE_WAITS (ACTIVATE_TRACKER | ACTIVATE_IGATE | ACTIVATE_DIGI | ACTIVATE_WX | ACTIVATE_TELEMETRY | ACTIVATE_WIFI)


// #include <FS.h>
// #include <SD.h>
// #include <SPIFFS.h>
// #include "soc/rtc_wdt.h"
// #include <AX25.h>

// #include "HardwareSerial.h"
// #include "EEPROM.h"

#define MODE_A 0
#define MODE_B 1
#define MODE_C 2

// Maximum absolute frequency offset in Hz (field is int32_t; the radio's own
// band check still rejects a resulting frequency outside its tuning range).
#define RF_FREQ_OFFSET_MAX 1000000

// The bits of wifi_mode.
#define WIFI_OFF_FIX 0
#define WIFI_AP_FIX 1
#define WIFI_STA_FIX 2
#define WIFI_AP_STA_FIX 3

// The bits of Configuration::log.
#define LOG_TRACKER (1 << 0)
#define LOG_IGATE (1 << 1)
#define LOG_DIGI (1 << 2)
#define LOG_WX (1 << 3)
#define LOG_STATUS (1 << 4)
#define LOG_FLASH (1 << 5) // Also append the rows to monthly files in LittleFS.

typedef struct wifi_struct
{
	bool enable;
	char wifi_ssid[32];
	char wifi_pass[63];
} wifiSTA;

// The settings of one radio. Saved under the key prefix "rf" for the first one
// and "rf1" for the second, see config/json_fields.cpp.
struct RadioConfig
{
	bool en;
	uint8_t type; // RF_SX1262 and so on
	uint8_t mode; // RF_MODE_LoRa and so on
	float freq;	  // MHz
	int32_t freq_offset; // Hz, added to freq
	float bw;			 // Band Width for LoRa/GFSK
	float br;			 // Baud Rate for GFSK
	uint8_t sf;
	uint8_t cr;
	uint8_t sync;
	int8_t power;
	int8_t pa; // external PA gain in dB (added to TX power for the mW display)
	int8_t max_power; // maximum PA output in dBm, must stay above pa
	uint8_t preamble;
	uint8_t lna;
	int8_t lna_ext; // external RX amplifier gain in dB, removed from the reported RSSI
	bool ax25;
	bool truncate; // Cut a frame over the 64 byte FSK limit of an SX127x instead of dropping it.
	uint8_t shaping;
	uint8_t encoding;
	bool rx_boost;
	bool cad;

	int8_t tx_gpio = -1; // LORA ANTENNA TX ENABLE
	int8_t rx_gpio = -1;
	int8_t dio1_gpio = 3;
	int8_t reset_gpio = 5;
	int8_t dio0_gpio = 4;
	int8_t dio2_gpio = -1;
	int8_t nss_gpio = 8;
	int8_t sclk_gpio = 10; // Both radios use the bus pins of the first one.
	int8_t miso_gpio = 6;
	int8_t mosi_gpio = 7;
	bool tx_active = 1;
	bool rx_active = 1;
	bool reset_active = 0;
	bool nss_active = 0;
};

typedef struct Config_Struct
{
	float timeZone;
	bool synctime;

	// WiFi/BT/RF
	uint8_t wifi_mode; // WIFI_AP,WIFI_STA,WIFI_AP_STA,WIFI_OFF
	int8_t wifi_power;
	//--WiFi Client
	wifiSTA wifi_sta[5];
	// bool wifi_client;
	// char wifi_ssid[32];
	// char wifi_pass[63];
	//--WiFi AP
	// bool wifi_ap;
	uint8_t wifi_ap_ch;
	char wifi_ap_ssid[32];
	char wifi_ap_pass[63];

	//--Blue Tooth
	bool bt_slave;
	bool bt_master;
	uint8_t bt_mode;
	char bt_name[btNameSize];
	uint32_t bt_pin;
	int8_t bt_power; // dBm
	char bt_uuid[bleUuidSize];
	char bt_uuid_rx[bleUuidSize];
	char bt_uuid_tx[bleUuidSize];

	//--RF Module
	RadioConfig rf;

	RadioConfig rf1;

	// TX channel selection for the second radio (RF2)
	bool igate_loc2rf2;
	bool digi_loc2rf2;
	bool trk_loc2rf2;
	bool tlm0_2rf2;
	bool msg_rf2;

	// IGATE
	bool igate_en;
	bool rf2inet;
	bool inet2rf;
	bool igate_loc2rf;
	bool igate_loc2inet;
	uint16_t rf2inetFilter;
	uint16_t inet2rfFilter;
	//--APRS-IS
	uint8_t igate_ssid;
	uint16_t aprs_port;
	char igate_mycall[10];
	char igate_host[20];
	//char igate_passcode[6];
	char igate_filter[30];
	//--Position
	bool igate_bcn;
	bool igate_gps;
	bool igate_timestamp;
	float igate_lat;
	float igate_lon;
	float igate_alt;
	uint16_t igate_interval;
	char igate_symbol[3] = "N&";
	char igate_object[10];
	char igate_phg[8];
	uint8_t igate_path;
	char igate_comment[COMMENT_SIZE];
	uint16_t igate_sts_interval;
	char igate_status[STATUS_SIZE];
	//--Filter

	// DIGI REPEATER
	bool digi_en;
	bool digi_auto;
	bool digi_loc2rf;
	bool digi_loc2inet;
	bool digi_timestamp;
	uint8_t digi_ssid;
	char digi_mycall[10];
	uint8_t digi_path;
	uint16_t digi_delay; // ms
	uint16_t digiFilter;
	//--Position
	bool digi_bcn;
	// bool digi_compress = false;
	// bool digi_altitude = false;
	bool digi_gps;
	float digi_lat;
	float digi_lon;
	float digi_alt;
	uint16_t digi_interval;
	char digi_symbol[3] = "N&";
	char digi_phg[8];
	char digi_comment[COMMENT_SIZE];
	uint16_t digi_sts_interval;
	char digi_status[STATUS_SIZE];

	// TRACKER
	bool trk_en;
	bool trk_loc2rf;
	bool trk_loc2inet;
	bool trk_timestamp;
	uint8_t trk_ssid;
	char trk_mycall[10];
	uint8_t trk_path;
	//--Position
	bool trk_gps;
	float trk_lat;
	float trk_lon;
	float trk_alt;
	uint16_t trk_interval = 60;
	bool trk_smartbeacon = false;
	bool trk_compress = false;
	bool trk_altitude = false;
	bool trk_log = false;
	bool trk_rssi = false;
	bool trk_snr = false;
	bool trk_freqerr = false;
	uint16_t trk_hspeed = 120;
	uint8_t trk_lspeed = 2;
	uint8_t trk_maxinterval = 15;
	uint8_t trk_mininterval = 5;
	uint8_t trk_minangle = 25;
	uint16_t trk_slowinterval = 600;
	char trk_symbol[3] = "\\>";
	char trk_symmove[3] = "/>";
	char trk_symstop[3] = "\\>";
	// char trk_btext[17] = "";
	char trk_comment[COMMENT_SIZE];
	char trk_item[10] = "";
	uint16_t trk_sts_interval;
	char trk_status[STATUS_SIZE];

	// WX
	alignas(4) bool wx_en; // The draft of settings/weather.cpp starts here and has floats.
	bool wx_2rf;
	bool wx_2rf2;
	bool wx_2inet;
	bool wx_timestamp;
	uint8_t wx_ssid;
	char wx_mycall[10];
	uint8_t wx_path;
	bool wx_gps;
	float wx_lat;
	float wx_lon;
	float wx_alt;
	uint16_t wx_interval;
	// int8_t wx_channel = 0;
	// uint8_t wx_type[32]; //Sensor number 32
	uint32_t wx_flage; // Fields of a report. Nothing reads it; the file and AT keep it.
	char wx_object[10];
	char wx_comment[COMMENT_SIZE];

	// Telemetry 0
	bool tlm0_en;
	bool tlm0_2rf;
	bool tlm0_2inet;
	uint8_t tlm0_ssid;
	char tlm0_mycall[10];
	uint8_t tlm0_path;
	uint16_t tlm0_data_interval;
	uint16_t tlm0_info_interval;
	char tlm0_PARM[13][10];
	char tlm0_UNIT[13][8];
	float tlm0_EQNS[5][3];
	uint8_t tlm0_BITS_Active;
	char tlm0_comment[COMMENT_SIZE];
	uint8_t tml0_data_channel[13];

	// Telemetry 1
	// bool tlm1_en;
	// bool tlm1_2rf;
	// bool tlm1_2inet;
	// uint8_t tlm1_ssid;
	// char tlm1_mycall[10];
	// uint8_t tlm1_path;
	// uint16_t tlm1_data_interval;
	// uint16_t tlm1_info_interval;
	// char tlm1_PARM[13][10];
	// char tlm1_UNIT[13][8];
	// float tlm1_EQNS[5][3];
	// uint8_t tlm1_BITS_Active;
	// char tlm1_comment[COMMENT_SIZE];
	// uint8_t tml1_data_channel[13];

	// OLED DISPLAY
	bool oled_enable;
	int32_t oled_timeout;
	uint8_t dim;
	uint8_t contrast;
	uint8_t startup;

	// Display
	uint32_t dispDelay;
	uint32_t filterDistant; // km. Farther stations open no popup. 0 is no limit.
	bool h_up = true;
	bool tx_display = true;
	bool rx_display = true;
	uint16_t dispFilter;
	bool dispRF;
	bool dispINET;

	// AFSK,TNC
	// bool audio_hpf;
	// bool audio_bpf;
	// uint8_t preamble;
	// uint8_t modem_type;
	uint16_t tx_timeslot;
	char ntp_host[20];

	// VPN wiregurad
	bool vpn;
	uint16_t wg_port;
	char wg_peer_address[32];
	char wg_local_address[16];
	char wg_netmask_address[16];
	char wg_gw_address[16];
	char wg_public_key[45];
	char wg_private_key[45];
	char wg_preshared_key[45]; // empty: none
	uint16_t wg_keepalive;     // seconds, 0: none
	char wg_allowed_ips[19];   // "a.b.c.d/n" of the server; empty: 0.0.0.0/0
	uint16_t wg_mtu;           // bytes of a packet in the tunnel, 0: 1420

	char http_username[32];
	char http_password[64];
	char web_language[8]; // A code such as "th". Empty: that of the browser.

	char path[4][72];

	// GNSS
	bool gnss_enable;
	int8_t gnss_pps_gpio = -1;
	int8_t gnss_channel = 0;
	uint16_t gnss_tcp_port;
	char gnss_tcp_host[20];
	char gnss_at_command[30];

	bool i2c_enable;
	int8_t i2c_sda_pin = -1;
	int8_t i2c_sck_pin = -1;
	int8_t i2c_rst_pin = -1;
	uint32_t i2c_freq = 400000;
	// #if SOC_I2C_NUM > 1
	bool i2c1_enable;
	int8_t i2c1_sda_pin = -1;
	int8_t i2c1_sck_pin = -1;
	uint32_t i2c1_freq = 100000;
	// #endif

	bool onewire_enable = false;
	int8_t onewire_gpio = -1;

	// The speed comes first, so that the ports lie at even distances (settings/hardware.cpp).
	uint32_t uart0_baudrate;
	bool uart0_enable = false;
	int8_t uart0_tx_gpio = -1;
	int8_t uart0_rx_gpio = -1;
	int8_t uart0_rts_gpio = -1;

	uint32_t uart1_baudrate;
	bool uart1_enable = false;
	int8_t uart1_tx_gpio = -1;
	int8_t uart1_rx_gpio = -1;
	int8_t uart1_rts_gpio = -1;

	// #if SOC_UART_NUM > 2
	uint32_t uart2_baudrate;
	bool uart2_enable = false;
	int8_t uart2_tx_gpio = -1;
	int8_t uart2_rx_gpio = -1;
	// #endif

	bool modbus_enable = false;
	uint8_t modbus_address = 0;
	int8_t modbus_channel = -1;
	int8_t modbus_de_gpio = -1;

	bool counter0_enable = false;
	bool counter0_active = 0;
	int8_t counter0_gpio = -1;

	bool counter1_enable = false;
	bool counter1_active = 0;
	int8_t counter1_gpio = -1;

	bool ext_tnc_enable = false;
	int8_t ext_tnc_channel = 0;
	int8_t ext_tnc_mode = 0;

	// Sleep mode
	bool pwr_en;
	uint8_t pwr_mode;
	uint16_t pwr_sleep_interval; // sec
	uint16_t pwr_stanby_delay;	 // sec
	uint8_t pwr_sleep_activate;
	int8_t pwr_gpio = -1;
	bool pwr_active = 1;
	bool disp_flip;
	uint8_t disp_brightness;

	bool custom_wiring; // The pins are not those of the board; see config/wiring.h
	// Read from a file, so a save keeps what that has for the parts that this build lacks.
	// Factory settings have nothing to keep. Not saved.
	bool keep_absent_keys;

	uint16_t log = 0;

	uint8_t sensor_notes[SENSOR_NUMBER]; // SensorNote of config/normalize.h
	SensorInfo sensor[SENSOR_NUMBER];

	bool trk_tlm_avg[5];
	uint8_t trk_tlm_sensor[5];
	uint8_t trk_tlm_precision[5];
	float trk_tlm_factor[5]; // Before the offset.
	float trk_tlm_offset[5];
	char trk_tlm_PARM[5][10];
	char trk_tlm_UNIT[5][8];
	float trk_tlm_EQNS[5][3];

	bool digi_tlm_avg[5];
	uint8_t digi_tlm_sensor[5];
	uint8_t digi_tlm_precision[5];
	float digi_tlm_factor[5]; // Before the offset.
	float digi_tlm_offset[5];
	char digi_tlm_PARM[5][10];
	char digi_tlm_UNIT[5][8];
	float digi_tlm_EQNS[5][3];

	bool igate_tlm_avg[5];
	uint8_t igate_tlm_sensor[5];
	uint8_t igate_tlm_precision[5];
	float igate_tlm_factor[5]; // Before the offset.
	float igate_tlm_offset[5];
	char igate_tlm_PARM[5][10];
	char igate_tlm_UNIT[5][8];
	float igate_tlm_EQNS[5][3];

	bool wx_sensor_enable[WX_SENSOR_NUM];
	bool wx_sensor_avg[WX_SENSOR_NUM];
	uint8_t wx_sensor_ch[WX_SENSOR_NUM];

	bool ppp_enable = false;
	char ppp_apn[apnSize];
	char ppp_pin[simPinSize];
	int8_t ppp_rst_gpio = -1;
	int8_t ppp_tx_gpio = -1;
	int8_t ppp_rx_gpio = -1;
	int8_t ppp_rts_gpio = -1;
	int8_t ppp_cts_gpio = -1;
	int8_t ppp_dtr_gpio = -1;
	int8_t ppp_ri_gpio = -1;
	bool ppp_rst_active = 0;
	uint16_t ppp_rst_delay = 1000;
	int8_t ppp_pwr_gpio = -1;
	bool ppp_pwr_active = 0;
	uint8_t ppp_serial = 1;
	uint32_t ppp_serial_baudrate = 115200;
	uint8_t ppp_model = 0;
	uint8_t ppp_flow_ctrl = 0;
	bool ppp_gnss = false;
	bool ppp_napt = true;

	// MQTT Config
// The bits of mqtt_topic_flag that something reads.
#define MQTT_TOPIC_TNC (1 << 0)
#define MQTT_TOPIC_WX (1 << 1)
#define MQTT_TOPIC_ALL (MQTT_TOPIC_TNC | MQTT_TOPIC_WX)
	bool en_mqtt;
	char mqtt_host[mqttTextSize];
	char mqtt_topic[mqttTextSize];
	char mqtt_subscribe[mqttTextSize];
	char mqtt_user[mqttUserSize];
	char mqtt_pass[mqttTextSize];
	uint16_t mqtt_port;
	uint16_t mqtt_topic_flag;
	uint16_t mqtt_subscribe_flag;

	// Syslog
	bool en_syslog;
	bool syslog_log_page; // The tab Logging of the web pages.
	uint8_t syslog_level; // 0 error, 1 warning, 2 info, 3 debug
	uint16_t syslog_port;
	char syslog_server[syslogServerSize];

	uint8_t trk_mice_type;
	uint8_t trk_tlm_interval;
	uint8_t digi_tlm_interval;
	uint8_t igate_tlm_interval;
	char host_name[32];
	uint16_t reset_timeout; // minute
	bool at_cmd_mqtt;
	fw::CommandMode message_commands;
	bool at_cmd_bluetooth;
	uint8_t at_cmd_uart;

	//Message
	bool msg_enable;
	char msg_mycall[10];
	uint8_t msg_path;
	bool msg_rf;
	bool msg_inet;
	bool msg_encrypt;
	char msg_key[33];
	uint8_t msg_retry;
	uint16_t msg_interval;

} Configuration;

// One shared instance, in src/config/active.cpp.
extern Configuration config;

bool saveConfiguration(const char *filename, const Configuration &config);
struct LoadResult
{
    bool loaded = false;
    // The settings are now different from the file, because an older version has written
    // it. Save them once after the start.
    bool converted = false;
    // A read or allocation failed. The primary may still be good, even when a
    // backup loaded into RAM. Never write the fallback over the primary.
    bool mustKeep = false;
    // Bit 0 and 1: the stored power of this radio was too much for the PA of the board.
    uint8_t lowered = 0;
    explicit operator bool() const { return loaded; }
};
// Uses the copy if the file is missing or damaged. If both are, one of them is kept under
// the name config_paths::brokenFile. Without a result config stays as it is.
LoadResult loadConfiguration(const char *filename, Configuration &config);
// For a settings file from outside. It must not let messages run commands: only the
// owner allows that, on the web page. wasOn tells that the file is changed now.
// NotSettings: the file is left alone, because loadConfiguration() does not take it either.
enum class FileCheck : uint8_t { Good, NotSettings, Failed };
FileCheck switchOffMessageCommands(const char *filename, bool &wasOn);
void loadBootConfiguration();
// Makes these the settings of a new device, whatever they were. It saves nothing. While
// other tasks run, fill in a copy and take it over under an Edit.
void defaultConfig(Configuration &config);
