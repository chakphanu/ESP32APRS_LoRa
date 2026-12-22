#include "board_defaults.h"

#include "main.h"
#include "board/pmu_pins.h"
#include "board/t_beam_1w_pins.h"

namespace fw::settings {
namespace {

struct RadioPins
{
    int8_t cs, sclk, miso, mosi, reset;
    int8_t dio0; // BUSY of an SX126x
    int8_t dio1 = -1;
    int8_t rxEnable = -1;
};

[[maybe_unused]] void setRadio(RadioConfig &radio, uint8_t type, const RadioPins &pins)
{
    radio.en = true;
    radio.type = type;
    radio.nss_gpio = pins.cs;
    radio.sclk_gpio = pins.sclk;
    radio.miso_gpio = pins.miso;
    radio.mosi_gpio = pins.mosi;
    radio.reset_gpio = pins.reset;
    radio.dio0_gpio = pins.dio0;
    radio.dio1_gpio = pins.dio1;
    radio.tx_gpio = -1;
    radio.rx_gpio = pins.rxEnable;
    radio.tx_active = 1;
    radio.rx_active = 1;
    radio.reset_active = 0;
    radio.nss_active = 0;
}

// Slow and narrow, for the 2 m band.
[[maybe_unused]] void setVhf(RadioConfig &radio, int32_t offset)
{
    radio.freq = 144.410;
    radio.freq_offset = offset;
    radio.bw = 10.4F;
    radio.sf = 8;
    radio.cr = 5;
    radio.power = 20;
}

[[maybe_unused]] void setUart0Pins(Configuration &config, int8_t rx, int8_t tx)
{
    config.uart0_rx_gpio = rx;
    config.uart0_tx_gpio = tx;
}

[[maybe_unused]] void setUart1(Configuration &config, int8_t rx, int8_t tx, uint32_t baud = 9600)
{
    config.uart1_enable = true;
    config.uart1_baudrate = baud;
    config.uart1_rx_gpio = rx;
    config.uart1_tx_gpio = tx;
}

[[maybe_unused]] void setGnssOnUart1(Configuration &config, int8_t rx, int8_t tx, uint32_t baud = 9600)
{
    config.gnss_enable = true;
    config.gnss_channel = 2;
    setUart1(config, rx, tx, baud);
}

[[maybe_unused]] void setI2c(Configuration &config, int8_t sda, int8_t sck)
{
    config.i2c_enable = true;
    config.i2c_sda_pin = sda;
    config.i2c_sck_pin = sck;
}

[[maybe_unused]] void setI2c1(Configuration &config, int8_t sda, int8_t sck)
{
    config.i2c1_enable = true;
    config.i2c1_sda_pin = sda;
    config.i2c1_sck_pin = sck;
}

[[maybe_unused]] void setPower(Configuration &config, int8_t pin, bool active)
{
    config.pwr_gpio = pin;
    config.pwr_active = active;
}

[[maybe_unused]] void setTrackerChannel(Configuration &config, unsigned index, uint8_t sensor, uint8_t precision,
                                        const char *name, const char *unit, float factor)
{
    config.trk_tlm_sensor[index] = sensor;
    config.trk_tlm_precision[index] = precision;
    setText(config.trk_tlm_PARM[index], name);
    setText(config.trk_tlm_UNIT[index], unit);
    config.trk_tlm_EQNS[index][1] = factor;
}

} // namespace

void setBoardDefaults([[maybe_unused]] Configuration &config)
{
#ifdef TTGO_LORA32_V1
    setRadio(config.rf, RF_SX1276, {18, 5, 19, 27, 14, 26});
    setUart0Pins(config, 3, 1);
    setI2c(config, 4, 15);
    setPower(config, -1, 0);

#elif defined(TTGO_T1)
    setRadio(config.rf, RF_SX1278, {27, 14, 2, 15, 26, 25});
    setUart0Pins(config, 3, 1);
    config.uart1_rx_gpio = 32;
    config.uart1_tx_gpio = 33;
    setI2c(config, 22, 21);
    setPower(config, -1, 0);

#elif defined(TTGO_LORA32_V1_6)
    setRadio(config.rf, RF_SX1276, {18, 5, 19, 27, 23, 26, 33});
    config.rf.dio2_gpio = 32;
    setUart0Pins(config, 3, 1);
    setI2c(config, 21, 22);
    setPower(config, -1, 0);

#elif defined(TTGO_LORA32_V21)
    setRadio(config.rf, RF_SX1278, {18, 5, 19, 27, 23, 26, 33});
    config.rf.dio2_gpio = 32;
    setUart0Pins(config, 3, 1);
    setI2c(config, 21, 22);
    setPower(config, -1, 0);

#elif defined(LORA_TRACKER)
    setRadio(config.rf, RF_SX1262, {8, 10, 6, 7, 5, 4, 3});
    setPower(config, 2, 0);
    config.oled_enable = false;
    config.i2c_enable = false;
    config.i2c_sda_pin = 21;
    config.i2c_sck_pin = 20;
    config.uart0_enable = false;
    setGnssOnUart1(config, 19, -1);
    setText(config.wifi_ap_ssid, "LoRaTracker");
    setSensor(config.sensor[0], true, 2, 0, SENSOR_BAT_VOLTAGE, "Battery", "V", 0.00768F);
    setSensor(config.sensor[1], true, 18, 0, SENSOR_SAT_NUM, "Satellite", "");
    config.trk_interval = 10;
    setTrackerChannel(config, 0, 1, 2, "BAT", "V", 0.01F);
    setTrackerChannel(config, 1, 2, 0, "SAT", "", 1);
    // Each device starts with a call sign of its own.
    char name[13];
    snprintf(name, sizeof(name), "0%03X", static_cast<uint16_t>(ESP.getEfuseMac() >> 28));
    setText(config.igate_mycall, name);
    setText(config.trk_mycall, name);
    setText(config.digi_mycall, name);
    setText(config.msg_mycall, name);
    setText(config.tlm0_mycall, name);
    setText(config.wx_mycall, name);

#elif defined(HT_CT62)
    setRadio(config.rf, RF_SX1262, {8, 10, 6, 7, 5, 4, 3});
    config.oled_enable = false;
    config.i2c_enable = false;

#elif defined(ESP32C3_MINI)
    setRadio(config.rf, RF_SX1268, {1, 10, 4, 3, -1, 7});
    config.rf.en = false;
    setUart0Pins(config, 20, 21);
    setI2c(config, 5, 6);
    setPower(config, 8, 0);

#elif defined(ESP32_C6_DEVKIT)
    setRadio(config.rf, RF_SX1262, {8, 10, 6, 7, 5, 4, 3});

#elif defined(ESP32_DIY_LoRa_GPS)
    setRadio(config.rf, RF_SX1278, {18, 5, 19, 27, 14, 26, 33});
    setUart0Pins(config, 3, 1);
    setI2c(config, 4, 15);
    setPower(config, 21, 0);
    setGnssOnUart1(config, 12, -1);

#elif defined(TTGO_T_Beam_V1_2)
    setRadio(config.rf, RF_SX1278, {18, 5, 19, 27, 23, 26});
    setUart1(config, 34, 12);
    setI2c(config, 13, 14);
    setI2c1(config, PMU_I2C_SDA, PMU_I2C_SCL);
    config.at_cmd_uart = 2;

#elif defined(T_BEAM_S3_SUPREME)
    setRadio(config.rf, RF_SX1262, {10, 12, 13, 11, 5, 4, 1});
    setUart0Pins(config, 3, 1);
    setGnssOnUart1(config, 9, 8);
    setI2c(config, 17, 18);
    setI2c1(config, PMU_I2C_SDA, PMU_I2C_SCL);
    config.at_cmd_uart = 4;

#elif defined(T_BEAM_S3_BPF)
    // Pin 39 switches the LNA of the module on for RX.
    setRadio(config.rf, RF_SX1278, {1, 12, 13, 11, 18, 14, 21, 39});
    setVhf(config.rf, 0);
    setUart0Pins(config, 44, 43);
    setGnssOnUart1(config, 5, 6);
    setI2c(config, PMU_I2C_SDA, PMU_I2C_SCL);
    config.at_cmd_uart = 4;

#elif defined(T_BEAM_S3_1W)
    namespace pins = fw::board::tbeam1w;
    // The RX/TX RF path is switched by the SX1262 DIO2; the module Ctrl pin
    // only powers the RX LNA (HIGH in RX, LOW in TX and idle).
    setRadio(config.rf, RF_SX1262, {pins::radioCs, pins::radioSck, pins::radioMiso, pins::radioMosi, pins::radioReset,
                                    pins::radioBusy, pins::radioDio1, pins::radioLna});
    config.rf.tx_active = 0;
    // SX1262 drive level; the module PA adds ~12 dBm (22 dBm -> 32 dBm).
    config.rf.pa = 19;
    config.rf.max_power = 36;
    config.rf.lna_ext = 15;
    config.uart0_enable = false;
    setUart0Pins(config, 44, 43);
    setGnssOnUart1(config, 5, 6);
    setI2c(config, 8, 9);
    config.at_cmd_uart = 4;
    setPower(config, pins::radioPower, 1);

#elif defined(HELTEC_V3_GPS)
    setRadio(config.rf, RF_SX1262, {8, 9, 11, 10, 12, 13, 14});
    setUart1(config, 19, 20);
    setI2c(config, 17, 18);
    setPower(config, 36, 0);
    config.at_cmd_uart = 2;

#elif defined(APRS_LORA_HT)
    setRadio(config.rf, RF_SX1268, {17, 18, 8, 10, 11, 14, 45});
    config.rf.pa = 15;
    config.rf.max_power = 30;
    config.rf.lna_ext = 5;
    setGnssOnUart1(config, 44, 43);
    setI2c(config, 21, 47);
    setPower(config, 41, 1);
    setText(config.wifi_ap_ssid, "LoRa_HT");
    config.at_cmd_uart = 4;

#elif defined(HELTEC_HTIT_TRACKER)
    setRadio(config.rf, RF_SX1262, {8, 9, 11, 10, 12, 13, 14});
    setGnssOnUart1(config, 33, 34, 115200);
    setPower(config, 3, 1);
    config.at_cmd_uart = 4;

#elif defined(APRS_LORA_DONGLE)
    setRadio(config.rf, RF_SX1278, {11, 18, 8, 10, 12, 13, 14});
#ifdef VHF
    setVhf(config.rf, 1300);
#endif
    config.uart0_enable = true;
    config.uart0_baudrate = 9600;
    setUart0Pins(config, 44, 43);
    setGnssOnUart1(config, 4, 5);
    setI2c(config, 21, 47);
    setPower(config, 17, 1);
    config.at_cmd_uart = 4;

#elif defined(NAWS4)
    setRadio(config.rf, RF_SX1278, {17, 11, 15, 10, 9, 7});
    config.rf.freq_offset = 2500;
    config.rf.power = 20;
    config.rf.rx_boost = false;

    setRadio(config.rf1, RF_SX1278, {16, 11, 15, 10, 46, 6, 5});
    setVhf(config.rf1, 1300);
    config.rf1.sync = 0x12;
    config.rf1.preamble = 8;
    config.rf1.lna = 1;
    config.rf1.mode = RF_MODE_LoRa;
    config.rf1.ax25 = true;
    config.rf1.br = 9.6;
    config.rf1.shaping = 0x02;  // RADIOLIB_SHAPING_0_5
    config.rf1.encoding = 0x00; // RADIOLIB_ENCODING_NRZ
    config.rf1.rx_boost = false;

    config.gnss_channel = 3;
    config.uart0_enable = true;
    setUart0Pins(config, 44, 43);
    config.uart1_baudrate = 115200;
    config.uart1_rx_gpio = 42;
    config.uart1_tx_gpio = 41;
    config.uart2_enable = true;
    config.uart2_rx_gpio = 38;
    setI2c(config, 13, 14);
    setI2c1(config, 21, 47);
    config.oled_enable = false;

    setSensor(config.sensor[0], true, 15, 0, SENSOR_TEMPERATURE, "Temperature", "\302\260C", 1, 60);
    setSensor(config.sensor[1], true, 15, 1, SENSOR_HUMIDITY, "Humidity", "%RH", 1, 60);
    setSensor(config.sensor[2], true, 13, 2, SENSOR_PRESSURE, "Pressure", "hPa", 1, 60);
    setSensor(config.sensor[3], true, 5, 1, SENSOR_RAIN, "Rain", "mm", 0.2F, 60);
    // Davis Anemometer PN#6410
    setSensor(config.sensor[4], true, 6, 2, SENSOR_WIND_SPD, "WindSpeed", "kPh", 0.06F, 60);
    setSensor(config.sensor[5], true, 29, 0, SENSOR_WIND_DIR, "WindCourse", "\302\260", 0.00271F, 60);
    setSensor(config.sensor[6], true, 29, 1, SENSOR_LUMINOSITY, "Luminosity", "W/m\302\263", 0.01412F, 60);
    setSensor(config.sensor[7], true, 27, 0, SENSOR_VOLTAGE, "Voltage", "V", 1, 60);
    setSensor(config.sensor[8], true, 27, 0, SENSOR_CURRENT, "Current", "A", 1, 60);
    setSensor(config.sensor[9], true, 29, 3, SENSOR_VOLTAGE, "Voltage", "V", 0.00018F, 60);

    config.en_mqtt = true;
    setText(config.mqtt_topic, "/NAWS4/WEATHER/sample");
    setText(config.mqtt_subscribe, "/NAWS4/ctl");

    config.ppp_enable = true;
    config.ppp_gnss = false;
    config.ppp_serial = 2;
    config.ppp_rx_gpio = 42;
    config.ppp_tx_gpio = 41;
    config.ppp_rst_gpio = 8;
    config.ppp_rst_active = 1;
    config.ppp_dtr_gpio = 39;
    config.ppp_ri_gpio = 40;
#elif defined(BV5DJ_BOARD)
    // Nobody knows the bus of its radio. The one in config.h has pins of the flash here.
    config.rf.nss_gpio = config.rf.sclk_gpio = config.rf.miso_gpio = config.rf.mosi_gpio = -1;
#endif

#ifdef BUOY // Together with one of the boards above.
    setText(config.wifi_ap_ssid, "CBBT00");
    config.log |= LOG_TRACKER;
    setPower(config, 2, 1);
    setText(config.trk_symbol, "\\N");
    config.trk_loc2inet = true;
    config.trk_smartbeacon = false;
    config.trk_en = true;
    config.trk_ssid = 11;
    config.igate_en = true;
    config.aprs_port = 24580;
    setText(config.igate_mycall, "CBBT0");
    setText(config.trk_mycall, "CBBT0");
    config.rf.en = true;
    config.rf.power = 22;
    setGnssOnUart1(config, 19, 18);
    config.wifi_sta[1].enable = true;
    setText(config.wifi_sta[1].wifi_ssid, "BUOY");
    setText(config.wifi_sta[1].wifi_pass, "aprsthnetwork");
    setSensor(config.sensor[0], true, 2, 1, SENSOR_TEMPERATURE, "Temperature", "\302\260C");
    setSensor(config.sensor[1], true, 22, 0, SENSOR_BAT_VOLTAGE, "BAT", "V");
    config.sensor[0].averagerate = config.sensor[1].averagerate = 60;
    setTrackerChannel(config, 0, 1, 2, "TEMP", "\302\260C", 0.01F);
    setTrackerChannel(config, 1, 2, 2, "BAT", "V", 0.01F);
#endif
}

} // namespace fw::settings
