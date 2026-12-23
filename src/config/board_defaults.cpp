#include "board_defaults.h"

#include "main.h"
#include "config/second_radio.h"
#include "board/profile.h"

namespace fw::settings {
namespace {

void setRadio(RadioConfig &radio, const fw::board::Radio &from)
{
    radio.power = from.drive.factory;
    if (!from.chip)
        return;
    radio.pa = from.gain;
    radio.max_power = from.maxOutput;
    radio.lna_ext = from.rxGain;
    radio.freq_offset = from.offset;
    if (from.vhf)
    {
        radio.freq = 144.410;
        radio.bw = 10.4F;
        radio.sf = 8;
        radio.cr = 5;
    }
    radio.en = from.on;
    radio.type = from.chip;
    radio.nss_gpio = from.pins.cs;
    radio.sclk_gpio = from.pins.sclk;
    radio.miso_gpio = from.pins.miso;
    radio.mosi_gpio = from.pins.mosi;
    radio.reset_gpio = from.pins.reset;
    radio.dio0_gpio = from.pins.dio0;
    radio.dio1_gpio = from.pins.dio1;
    radio.dio2_gpio = from.pins.dio2;
    radio.tx_gpio = -1;
    radio.rx_gpio = from.pins.rxEnable;
    radio.tx_active = from.pins.txLevel;
    radio.rx_active = 1;
    radio.reset_active = 0;
    radio.nss_active = 0;
}

constexpr bool known(const fw::board::Uart &uart) { return uart.rx >= 0 || uart.tx >= 0; }

// What a board has no pins for stays as defaultConfig() has set it.
void setFromProfile(Configuration &config)
{
    constexpr const fw::board::Profile &board = fw::board::profile;
    if (board.accessPoint)
        setText(config.wifi_ap_ssid, board.accessPoint);
    setRadio(config.rf, board.radio[0]);
    if (RadioConfig *const second = secondRadio(config))
        setRadio(*second, board.radio[1]);

    if (known(board.uart0))
    {
        config.uart0_rx_gpio = board.uart0.rx;
        config.uart0_tx_gpio = board.uart0.tx;
        if (board.uart0.on)
            config.uart0_enable = true;
        if (board.uart0.baud)
            config.uart0_baudrate = board.uart0.baud;
    }
    if (known(board.uart1))
    {
        config.uart1_rx_gpio = board.uart1.rx;
        config.uart1_tx_gpio = board.uart1.tx;
        config.uart1_enable = board.uart1.on;
        if (board.uart1.baud)
            config.uart1_baudrate = board.uart1.baud;
    }
    if (board.gnss)
    {
        config.gnss_enable = true;
        config.gnss_channel = 2;
    }

    if (!board.display)
        config.oled_enable = config.i2c_enable = false;
    if (board.i2c.sda >= 0)
    {
        config.i2c_enable = board.i2c.on;
        config.i2c_sda_pin = board.i2c.sda;
        config.i2c_sck_pin = board.i2c.scl;
    }
    if (board.i2c1.sda >= 0)
    {
        config.i2c1_enable = true;
        config.i2c1_sda_pin = board.i2c1.sda;
        config.i2c1_sck_pin = board.i2c1.scl;
    }
    config.pwr_gpio = board.power.pin;
    config.pwr_active = board.power.level;
    config.at_cmd_uart = board.atPort;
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

void setBoardDefaults(Configuration &config)
{
    setFromProfile(config);

// What is a choice for the use of a device and not a part of its board.
    constexpr auto preset = fw::board::profile.preset;
    if constexpr (preset == fw::board::Preset::LoraTracker)
    {
        config.uart0_enable = false;
        setSensor(config.sensor[0], true, 2, 0, SENSOR_BAT_VOLTAGE, "Battery", 0.00768F);
        setSensor(config.sensor[1], true, 18, 0, SENSOR_SAT_NUM, "Satellite");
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

    }
    else if constexpr (preset == fw::board::Preset::Naws4)
    {
        config.rf.rx_boost = false;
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
        config.uart2_enable = true;
        config.uart2_rx_gpio = 38;

        setSensor(config.sensor[0], true, 15, 0, SENSOR_TEMPERATURE, "Temperature", 1, 60);
        setSensor(config.sensor[1], true, 15, 1, SENSOR_HUMIDITY, "Humidity", 1, 60);
        setSensor(config.sensor[2], true, 13, 2, SENSOR_PRESSURE, "Pressure", 1, 60);
        setSensor(config.sensor[3], true, 5, 1, SENSOR_RAIN, "Rain", 0.2F, 60);
        // Davis Anemometer PN#6410
        setSensor(config.sensor[4], true, 6, 2, SENSOR_WIND_SPD, "WindSpeed", 3.6F, 60); // For one pulse a second.
        setSensor(config.sensor[5], true, 29, 0, SENSOR_WIND_DIR, "WindCourse", 0.00271F, 60);
        setSensor(config.sensor[6], true, 29, 1, SENSOR_LUMINOSITY, "Luminosity", 0.01412F, 60);
        setSensor(config.sensor[7], true, 27, 0, SENSOR_VOLTAGE, "Voltage", 1, 60);
        setSensor(config.sensor[8], true, 27, 0, SENSOR_CURRENT, "Current", 1, 60);
        setSensor(config.sensor[9], true, 29, 3, SENSOR_VOLTAGE, "Voltage", 0.00018F, 60);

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

    }
    else if constexpr (preset == fw::board::Preset::NoRadioBus)
    {
        // Nobody knows the bus of its radio. The one in config.h has pins of the flash here.
        config.rf.nss_gpio = config.rf.sclk_gpio = config.rf.miso_gpio = config.rf.mosi_gpio = -1;
    }

    if constexpr (fw::feature::buoy) // Together with one of the boards above.
    {
        setText(config.wifi_ap_ssid, "CBBT00");
        config.log |= LOG_TRACKER;
        setText(config.trk_symbol, "\\N");
        config.trk_loc2inet = true;
        config.trk_smartbeacon = false;
        config.trk_en = true;
        config.trk_ssid = 11;
        config.igate_en = true;
        config.aprs_port = 24580;
        setText(config.igate_mycall, "CBBT0");
        setText(config.trk_mycall, "CBBT0");
        config.wifi_sta[1].enable = true;
        setText(config.wifi_sta[1].wifi_ssid, "BUOY");
        setText(config.wifi_sta[1].wifi_pass, "aprsthnetwork");
        setSensor(config.sensor[0], true, 2, 1, SENSOR_TEMPERATURE, "Temperature");
        setSensor(config.sensor[1], true, 22, 0, SENSOR_BAT_VOLTAGE, "BAT");
        config.sensor[0].averagerate = config.sensor[1].averagerate = 60;
        setTrackerChannel(config, 0, 1, 2, "TEMP", "\302\260C", 0.01F);
        setTrackerChannel(config, 1, 2, 2, "BAT", "V", 0.01F);
    }
}

} // namespace fw::settings
