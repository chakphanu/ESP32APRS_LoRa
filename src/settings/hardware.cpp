#include "core/features.h"
#include "core/table.h"
#include "config/wiring.h"
#include "pins.h"
#include "settings/groups.h"
#include "settings/placed.h"
#include "settings/ports.h"

// Settings that nothing reads are not here: the counters, the RTS pins of the UARTs, the
// levels of the radio pins and the 1-Wire pin.
namespace fw::settings {
namespace {

constexpr int noPin = -1;
// The distance to the same member of the second row of a list.
#define TO(first, second) offsetof(Configuration, second) - offsetof(Configuration, first)

// A port that was never used has 0. That is wrong only when it is on.
constexpr Option bauds[] = {{0, nullptr}, {2400, nullptr}, {4800, nullptr}, {9600, nullptr}, {19200, nullptr}, {28800, nullptr},
                            {38400, nullptr}, {57600, nullptr}, {76800, nullptr}, {115200, nullptr}, {230400, nullptr},
                            {460800, nullptr}, {576000, nullptr}, {921600, nullptr}};
constexpr Options baudsFor(bool enabled)
{
    return {bauds + enabled, static_cast<uint8_t>(sizeof(bauds) / sizeof(bauds[0]) - enabled)};
}

// None, the UARTs from 1, and 4 for USB or, with the GNSS receiver, a server.
constexpr unsigned notUart = 4;
constexpr Option threePorts[] = {{0, nullptr}, {1, nullptr}, {2, nullptr}, {3, nullptr}, {notUart, nullptr}};
constexpr Option twoPorts[] = {{0, nullptr}, {1, nullptr}, {2, nullptr}, {notUart, nullptr}};
constexpr Options ports = uartCount > 2 ? Options{threePorts, 5} : Options{twoPorts, 4};

constexpr Field uartRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, uart0_enable)},
    {"baud_rate", nullptr, Kind::Number, 0, 921600, Whole, SETTINGS_MEMBER(Configuration, uart0_baudrate)},
    {"rx_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, uart0_rx_gpio)},
    {"tx_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, uart0_tx_gpio)},
};
constexpr uint16_t uartStrides[] = {TO(uart0_enable, uart1_enable), TO(uart0_baudrate, uart1_baudrate),
                                    TO(uart0_rx_gpio, uart1_rx_gpio), TO(uart0_tx_gpio, uart1_tx_gpio)};
static_assert(uartStrides[0] == TO(uart1_enable, uart2_enable) && uartStrides[1] == TO(uart1_baudrate, uart2_baudrate) &&
              uartStrides[2] == TO(uart1_rx_gpio, uart2_rx_gpio) && uartStrides[3] == TO(uart1_tx_gpio, uart2_tx_gpio));
constexpr auto uart = place(uartRows, uartStrides);

void narrowUart(unsigned index, const void *draft, Limits &limits)
{
    if (index == uart.at("baud_rate"))
        limits.options = baudsFor(uart.flag(0, draft));
}

constexpr Field i2cRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, i2c_enable)},
    {"sda_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, i2c_sda_pin)},
    {"scl_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, i2c_sck_pin)},
    {"clock", "Hz", Kind::Number, 1000, 800000, Whole, SETTINGS_MEMBER(Configuration, i2c_freq)},
};
constexpr uint16_t i2cStrides[] = {TO(i2c_enable, i2c1_enable), TO(i2c_sda_pin, i2c1_sda_pin), TO(i2c_sck_pin, i2c1_sck_pin),
                                   TO(i2c_freq, i2c1_freq)};
constexpr auto i2c = place(i2cRows, i2cStrides);

constexpr Field modbusRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, modbus_enable)},
    {"uart", nullptr, Kind::Number, 0, uartCount, Whole, SETTINGS_MEMBER(Configuration, modbus_channel)},
    {"modbus_address", nullptr, Kind::Number, 0, 247, Whole, SETTINGS_MEMBER(Configuration, modbus_address)},
    {"de_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, modbus_de_gpio)},
};
constexpr auto modbus = place(modbusRows);

constexpr Field tncRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, ext_tnc_enable)},
    {"uart_or_usb", nullptr, Kind::Number, 0, notUart, Whole, SETTINGS_MEMBER(Configuration, ext_tnc_channel)},
    {"protocol", nullptr, Kind::Number, 0, 3, Whole, SETTINGS_MEMBER(Configuration, ext_tnc_mode)},
};
constexpr auto tnc = place(tncRows);

constexpr Field allCommandRows[] = {
    {"uart_or_usb", nullptr, Kind::Number, 0, notUart, Whole, SETTINGS_MEMBER(Configuration, at_cmd_uart)},
    fw::table::from<Field>(fw::feature::mqtt),
    {"by_mqtt", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, at_cmd_mqtt)},
    fw::table::from<Field>(fw::feature::bluetooth),
    {"by_bluetooth", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, at_cmd_bluetooth)},
    fw::table::from<Field>(true),
};
constexpr auto commandRows = fw::table::kept<allCommandRows>();
constexpr auto commands = place(commandRows);

template <const auto &table> void narrowPort(unsigned index, const void *, Limits &limits)
{
    if (index == table.at("uart_or_usb"))
        limits.options = ports;
}

constexpr Field gnssRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, gnss_enable)},
    {"gnss_port", nullptr, Kind::Number, 0, notUart, Whole | Drives, SETTINGS_MEMBER(Configuration, gnss_channel)},
    {"server", nullptr, Kind::Text, 0, 0, Ip, SETTINGS_MEMBER(Configuration, gnss_tcp_host)}, // the task looks up no name
    {"port", nullptr, Kind::Number, 1, 65535, Whole, SETTINGS_MEMBER(Configuration, gnss_tcp_port)},
    {"gnss_command", nullptr, Kind::Text, 0, 0, Advanced, SETTINGS_MEMBER(Configuration, gnss_at_command)},
};
constexpr auto gnss = place(gnssRows);

void narrowGnss(unsigned index, const void *draft, Limits &limits)
{
    if (index == gnss.at("gnss_port"))
        limits.options = ports;
    if (index != gnss.at("server") && index != gnss.at("port"))
        return;
    limits.active = numberOf(gnss.fields[gnss.at("gnss_port")], draft) == notUart;
    limits.needed = true;
}

constexpr Field radioPins[] = {
    {"cs_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, nss_gpio)},
    {"reset_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, reset_gpio)},
    {"irq_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, dio1_gpio)},
    {"busy_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, dio0_gpio)},
    {"rx_switch_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, rx_gpio)},
    {"tx_switch_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, tx_gpio)},
    {"sclk_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, sclk_gpio)},
    {"miso_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, miso_gpio)},
    {"mosi_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(RadioConfig, mosi_gpio)},
};
constexpr unsigned radioPinCount = sizeof(radioPins) / sizeof(radioPins[0]), busPinCount = 3;
static_assert(sizeof(RadioConfig) <= maxDraft);

constexpr Field wiringRows[] = {
    {"custom_wiring", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, custom_wiring)},
};
constexpr auto wiring = place(wiringRows);

// Without the switch the pins are those of the board, so it puts them back.
void writeWiring(void *live, const void *draft, unsigned)
{
    Configuration &config = *static_cast<Configuration *>(live);
    config.custom_wiring = wiring.flag(0, draft);
    if (!config.custom_wiring)
        restoreWiring(config);
}

constexpr Field modemRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, ppp_enable)},
    {"apn", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, ppp_apn)},
    {"sim_pin", nullptr, Kind::Secret, 4, 0, Digits, SETTINGS_MEMBER(Configuration, ppp_pin)},
    {"modem_uart", nullptr, Kind::Number, 0, uartCount - 1, Whole, SETTINGS_MEMBER(Configuration, ppp_serial)},
    {"baud_rate", nullptr, Kind::Number, 0, 921600, Whole, SETTINGS_MEMBER(Configuration, ppp_serial_baudrate)},
    {"rx_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, ppp_rx_gpio)},
    {"tx_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, ppp_tx_gpio)},
    {"reset_pin", nullptr, Kind::Number, noPin, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, ppp_rst_gpio)},
    {"reset_high", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, ppp_rst_active)},
    {"reset_time", "ms", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(Configuration, ppp_rst_delay)},
    {"modem_gnss", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, ppp_gnss)},
    {"share", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, ppp_napt)},
};
constexpr auto modem = place(modemRows);

void narrowModem(unsigned index, const void *draft, Limits &limits)
{
    if (index == modem.at("baud_rate"))
        limits.options = baudsFor(modem.flag(0, draft));
}

} // namespace

extern const Group uartGroup = uart.group(narrowUart);
extern const Group i2cGroup = i2c.group();
extern const Group modbusGroup = modbus.group();
extern const Group tncGroup = tnc.group(narrowPort<tnc>);
extern const Group commandsGroup = commands.group(narrowPort<commands>);
extern const Group gnssGroup = gnss.group(narrowGnss);
// Both radios are on the bus of the first one.
extern const Group radioPinsGroup{radioPins, radioPinCount, sizeof(RadioConfig)};
extern const Group radio2PinsGroup{radioPins, radioPinCount - busPinCount, sizeof(RadioConfig)};
extern const Group wiringGroup{wiring.fields.data(), 1, wiring.size, nullptr, nullptr, writeWiring, wiring.places.data()};
extern const Group modemGroup = modem.group(narrowModem);

} // namespace fw::settings
