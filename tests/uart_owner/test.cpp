#include "bus/uart.h"
#include "uart_policy.h"
#include <Arduino.h>
#include <driver/uart.h>
#include <driver/gpio.h>
#include <esp32-hal-uart.h>
#include <esp32-hal-periman.h>
#include <PPP.h>
#include <cassert>
#include <cstring>
#include <type_traits>
#include <initializer_list>
#include <thread>

using namespace fw::bus;
using fw::settings::SerialSettings;
using fw::settings::UartSettings;

HardwareSerial Serial0(0), Serial1(1), Serial2(2), Usb(3);
PPPClass PPP;
thread_local bool locked = false;
int debugPort = -1;
unsigned pinWrites = 0;
unsigned pinAccesses = 0;
struct Pins {
    peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
    int8_t owner = -1;
    const char *tag = nullptr;
    int level = 0;
};
Pins pins[49];
struct Driver {
    int8_t rx = -1;
    int8_t tx = -1;
    uint32_t baud = 0;
    bool installed = false;
    bool attached = false;
};
Driver driver[3];
bool failBegin = false;
bool partialBegin = false;
void (*whileBegin)() = nullptr;
void (*whileObserve)() = nullptr;
void (*whilePinAccess)() = nullptr;
SerialSettings reentrantSettings{};
void checkPin(int pin) {
    assert(!locked && pin >= 0 && pin < 49);
    ++pinAccesses;
    if (whilePinAccess) {
        const auto call = whilePinAccess;
        whilePinAccess = nullptr;
        call();
    }
}
void clearPin(int pin)
{
    checkPin(pin);
    auto &p = pins[pin];
    if (p.type == ESP32_BUS_TYPE_UART_RX)
        driver[p.owner].rx = -1;
    if (p.type == ESP32_BUS_TYPE_UART_TX)
        driver[p.owner].tx = -1;
    if (p.tag && !strcmp(p.tag, "FW_MODBUS_DE"))
        assert(p.level == LOW);
    p = {};
}
void attach(int pin, peripheral_bus_type_t type, int owner)
{
    if (pin >= 0) {
        clearPin(pin);
        pins[pin].type = type;
        pins[pin].owner = owner;
        if (type == ESP32_BUS_TYPE_UART_RX) driver[owner].rx = pin;
        if (type == ESP32_BUS_TYPE_UART_TX) driver[owner].tx = pin;
    }
}
void HardwareSerial::begin(uint32_t baud, uint32_t mode, int8_t rx, int8_t tx)
{
    assert(!locked && controller < 3 && mode == SERIAL_8N1);
    ++begins;
    if (whileBegin) whileBegin();
    auto &d = driver[controller];
    if (failBegin) return;
    if (rx < 0) rx = d.rx;
    if (tx < 0) tx = d.tx;
    if (d.rx >= 0 && rx != d.rx) clearPin(d.rx);
    if (d.tx >= 0 && tx != d.tx) clearPin(d.tx);
    attach(rx, ESP32_BUS_TYPE_UART_RX, controller);
    attach(tx, ESP32_BUS_TYPE_UART_TX, controller);
    d.baud = baud == 0 ? 4800 : baud - 1;
    d.installed = true;
    d.attached = !partialBegin;
}
void HardwareSerial::begin(uint32_t baud) {
    assert(!locked && controller == 3 && baud == 115200);
    if (!rxCapacity) rxCapacity = 256;
    ++begins;
}
// Weak as in the core, which calls it before loopTask, setup() and any begin().
extern "C" __attribute__((weak)) void initVariant() {}
HardwareSerial::operator bool() const { assert(!locked); return driver[controller].installed && driver[controller].attached; }
uint32_t HardwareSerial::baudRate() { assert(!locked); return driver[controller].baud; }
int uart_get_baudrate(uart_port_t controller, uint32_t *baud) {
    assert(!locked);
    if (whileObserve) {
        const auto call = whileObserve;
        whileObserve = nullptr;
        call();
    }
    *baud = driver[controller].baud;
    return ESP_OK;
}
void pinMode(int pin, int mode) { checkPin(pin); assert(mode == INPUT_PULLUP || mode == INPUT || mode == OUTPUT); clearPin(pin); pins[pin].type = ESP32_BUS_TYPE_GPIO; ++pinWrites; }
void digitalWrite(int pin, int level) { checkPin(pin); assert(pins[pin].type == ESP32_BUS_TYPE_GPIO); pins[pin].level = level; }
int gpio_set_level(gpio_num_t pin, unsigned level) { checkPin(pin); pins[pin].level = level; return ESP_OK; }
uint32_t millis() { assert(!locked); return 123; }
bool uart_is_driver_installed(uart_port_t i) { assert(!locked); return driver[i].installed; }
int8_t uart_get_RxPin(uint8_t i) { assert(!locked); return driver[i].rx; }
int8_t uart_get_TxPin(uint8_t i) { assert(!locked); return driver[i].tx; }
int uartGetDebug() { assert(!locked); return debugPort; }
peripheral_bus_type_t perimanGetPinBusType(uint8_t p) { checkPin(p); return pins[p].type; }
int8_t perimanGetPinBusNum(uint8_t p) { checkPin(p); return pins[p].owner; }
void *perimanGetPinBus(uint8_t p, peripheral_bus_type_t type) {
    checkPin(p);
    if (pins[p].type != type) return nullptr;
    if (type == ESP32_BUS_TYPE_PPP_RX || type == ESP32_BUS_TYPE_PPP_TX)
        return pins[p].owner == -1 ? &PPP : nullptr;
    return &pins[p];
}
const char *perimanGetPinBusExtraType(uint8_t p) { checkPin(p); return pins[p].tag; }
bool perimanSetPinBusExtraType(uint8_t p, const char *tag) { checkPin(p); pins[p].tag = tag; return true; }
bool perimanClearPinBus(uint8_t p) { clearPin(p); return true; }
ExternalUart modem(int rx, int tx, int aux, uint32_t baud) {
    return {static_cast<int8_t>(rx), static_cast<int8_t>(tx), static_cast<int8_t>(aux), baud,
            ESP32_BUS_TYPE_PPP_RX, ESP32_BUS_TYPE_PPP_TX, &PPP, "PPP_MODEM_RST",
            reserveExternalUart};
}

SerialSettings defaults() {
    SerialSettings s{};
    s.externalUart = -1;
    for (auto &u : s.uart) u = {9600, -1, -1, false};
    return s;
}

void rxOnly() {
    auto s = defaults();
    s.uart[1] = {9600, 34, -1, true};
    s.gnssChannel = 2;
    initializeUarts(s, 0);
    assert(Serial1.begins == 1 && driver[1].tx == -1);
    const auto received = serialPort(s, SerialRole::Gnss, UartDirection::Rx);
    assert(received.stream == &Serial1 && received.effectiveBaud == 9599);
    const auto denied = serialPort(s, SerialRole::Gnss, UartDirection::Tx);
    assert(denied.status == SerialStatus::DirectionUnavailable && denied.effectiveBaud == 0);
    s.uart[1].rx = 12;
    assert(serialPort(s, SerialRole::Gnss, UartDirection::Rx).status == SerialStatus::PendingReboot);
    s.uart[1].rx = 34;
    driver[1].installed = false;
    assert(!serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    assert(!prepareGnssUart(s) && Serial1.begins == 1);
}

void terminal() {
    auto s = defaults();
    s.uart[0] = {9600, 44, 43, true};
    s.tncEnabled = true; s.tncChannel = 4; s.tncMode = 2;
    s.atChannel = 1;
    attach(44, ESP32_BUS_TYPE_UART_RX, 0);
    attach(43, ESP32_BUS_TYPE_UART_TX, 0);
    initializeUarts(s, 0);
    assert(Serial0.begins == 1);
    assert(serialPort(s, SerialRole::Tnc, UartDirection::Tx).stream == &Serial);
    assert(serialPort(s, SerialRole::At, UartDirection::Rx).stream == &Serial0);
    s.tncEnabled = false;
    assert(serialPort(s, SerialRole::At, UartDirection::Rx));
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Rx));
    s.gnssChannel = 1;
    assert(!serialPort(s, SerialRole::Gnss, UartDirection::Rx));
}

void conflict() {
    auto s = defaults();
    s.uart[1] = {9600, 12, 13, true};
    s.tncEnabled = true; s.tncChannel = 2; s.tncMode = 2;
    s.gnssChannel = 2;
    initializeUarts(s, 0);
    assert(Serial1.begins == 1);
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Rx));
    assert(!serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    s.tncEnabled = false;
    assert(serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    s.tncEnabled = true; s.gnssChannel = 0;
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Rx));
}

void onDemand() {
    auto s = defaults();
    s.uart[1] = {0, 5, -1, false};
    s.atChannel = 2; // No taskSerial at boot.
    initializeUarts(s, 0);
    s.gnssChannel = 2;
    reentrantSettings = s;
    whileBegin = [] {
        assert(!prepareGnssUart(reentrantSettings));
        assert(!serialPort(reentrantSettings, SerialRole::Gnss, UartDirection::Rx));
    };
    const auto prepared = prepareGnssUart(s);
    assert(prepared && prepared.effectiveBaud == 9599);
    assert(Serial1.begins == 1 && driver[1].baud == 9599);
    s.uart[1].enabled = true;
    assert(serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    assert(prepareGnssUart(s) && Serial1.begins == 1);
    s.gnssChannel = 1;
    s.uart[0] = {9600, 44, 43, false};
    assert(!prepareGnssUart(s) && !Serial0.begins);
}

void firstFailure() {
    auto s = defaults();
    s.uart[1] = {9600, 5, -1, true};
    s.gnssChannel = 2;
    failBegin = true;
    initializeUarts(s, 0);
    assert(!serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    failBegin = false;
    assert(prepareGnssUart(s));
    assert(Serial1.begins == 2);
}

void ppp() {
    auto s = defaults();
    s.externalUart = 1;
    s.uart[1] = {9600, 5, 6, true};
    s.uart[0] = {9600, 10, 11, true};
    ExternalUart w = modem(11, 12, 13, 921600);
    initializeUarts(s, 0, w);
    assert(externalUartApproved(1, w, true));
    assert(!externalUartApproved(0, w));
    auto changed = w; changed.baud--;
    assert(!externalUartApproved(1, changed));
    assert(Serial1.begins == 0 && Serial0.begins == 0);
    pins[13].type = ESP32_BUS_TYPE_GPIO;
    assert(!externalUartApproved(1, w));
    pins[13].tag = "PPP_MODEM_RST";
    assert(externalUartApproved(1, w));
    attach(11, ESP32_BUS_TYPE_PPP_RX, -1);
    attach(12, ESP32_BUS_TYPE_PPP_TX, -1);
    driver[1].installed = true;
    assert(externalUartApproved(1, w) && !externalUartApproved(1, w, true));
    s.externalUart = -1; s.gnssChannel = 2;
    assert(!prepareGnssUart(s));
    assert(Serial1.begins == 0);
}

// A claim of a build without the driver names no step: nothing is reserved for it.
void externalNoDriver() {
    auto s = defaults();
    s.externalUart = 1;
    s.uart[1] = {9600, 11, 12, true};
    ExternalUart w = modem(11, 12, -1, 921600);
    w.reserve = nullptr;
    initializeUarts(s, 0, w);
    assert(!externalUartApproved(1, w));
    assert(!Serial1.begins && !pinWrites);
    UartPinExclusion pins((uint64_t{1} << 11) | (uint64_t{1} << 12));
    assert(pins);
}

// The settings of the modem's UART claim no pins, also if the modem cannot start.
void pppFailed() {
#if SOC_UART_HP_NUM > 2
    auto s = defaults();
    s.externalUart = 1;
    s.uart[1] = {9600, 16, 17, true};
    s.uart[2] = {9600, 16, 17, false};
    s.gnssChannel = 3;
    initializeUarts(s, 0, modem(11, 12, -1, 0));
    assert(!externalUartApproved(1, modem(11, 12, -1, 0)));
    assert(prepareGnssUart(s) && !Serial1.begins && Serial2.begins == 1);
#endif
}

void modbus() {
    static_assert(!std::is_copy_constructible_v<ModbusLease>);
    static_assert(!std::is_move_constructible_v<ModbusLease>);
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, true};
    s.uart[0] = {9600, 3, 1, true};
    s.modbusChannel = 2;
    initializeUarts(s, uint64_t{1} << 14);
    for (int pin : {16, 17, 3, 1, 14, 255, -2, 34, 24}) {
        ModbusLease lease(s, pin);
        assert(!lease);
    }
    {
        ModbusLease lease(s, 15);
        assert(lease && lease.stream() == &Serial1 && lease.de() == 15);
        lease.setTransmit(true);
        assert(pins[15].level == HIGH);
        ModbusLease nested(s, 18);
        assert(!nested);
        s.modbusChannel = 1;
        ModbusLease other(s, 18);
        assert(!other);
        std::thread concurrent([&] {
            ModbusLease blocked(s, 18);
            assert(!blocked);
        });
        concurrent.join();
        lease.setTransmit(false);
        assert(pins[15].level == LOW);
        lease.setTransmit(true);
    }
    assert(pins[15].type == ESP32_BUS_TYPE_INIT);
    s.modbusChannel = 2;
    pins[18].type = ESP32_BUS_TYPE_GPIO;
    { ModbusLease busy(s, 18); assert(!busy); }
    assert(pins[18].type == ESP32_BUS_TYPE_GPIO);
    { ModbusLease lease(s, -1); assert(lease && lease.de() == -1); }
    { ModbusLease lease(s, 15); assert(lease); }
    assert(!serialPort(s, SerialRole::Modbus, UartDirection::RxTx));
    s.modbusChannel = 1;
    ModbusLease console(s, -1);
    assert(static_cast<bool>(console) == bool(ARDUINO_USB_CDC_ON_BOOT));
    assert(consoleStream() == &Serial);
}

void prebound() {
    auto s = defaults();
    debugPort = 0; // Core default for APRS HT with CDC disabled.
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, true};
    s.gnssChannel = 2;
    initializeUarts(s, 0);
    assert(Serial1.begins == 1 && serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    assert(driver[0].rx == -1 && driver[0].tx == -1 && !driver[0].installed);
    assert(pins[SOC_RX0].owner == 1 && pins[SOC_TX0].owner == 1);
    s.gnssChannel = 1;
    assert(!prepareGnssUart(s));
}

// The settings of a station with its Modbus line on the pads of UART0.
void preboundModbus(int channel) {
    auto s = defaults();
    debugPort = 0;
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[channel - 1] = {4800, SOC_RX0, SOC_TX0, true};
    s.modbusChannel = channel;
    initializeUarts(s, 0);
    assert(pins[SOC_RX0].owner == channel - 1 && pins[SOC_TX0].owner == channel - 1);
    const ModbusLease lease(s, -1);
    assert(lease && lease.stream());
}

void implicitPin() {
    auto s = defaults();
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[0] = {9600, SOC_RX0, -1, true};
    initializeUarts(s, 0);
    assert(Serial0.begins == 0 && pinWrites == 0);
}

void badProfiles() {
    auto s = defaults();
    s.uart[0] = {UART_BITRATE_MAX + 1, 8, 9, true};
    s.uart[1] = {9600, -2, 10, true};
    s.uart[2] = {9600, 11, 12, true};
    initializeUarts(s, uint64_t{1} << 11);
    assert(!Serial0.begins && !Serial1.begins && !Serial2.begins && pinWrites == 0);
}

void overlap() {
    auto s = defaults();
    s.uart[0] = {9600, 8, 9, true};
    s.uart[1] = {9600, 9, 10, true};
    initializeUarts(s, 0);
    assert(!Serial0.begins && !Serial1.begins && pinWrites == 0);
}

void third() {
    auto s = defaults();
#if SOC_UART_HP_NUM == 2 && SOC_UART_NUM == 3
    s.uart[2] = {9600, LP_RX0, LP_TX0, true};
#else
    s.uart[2] = {9600, 11, 12, true};
#endif
    s.gnssChannel = 3;
    initializeUarts(s, 0);
    auto port = serialPort(s, SerialRole::Gnss, UartDirection::Rx);
#if SOC_UART_NUM == 3 && (SOC_UART_HP_NUM == 3 || ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3,3,6))
    assert(Serial2.begins == 1 && port.stream == &Serial2);
#else
    assert(!Serial2.begins && !port);
#endif
}

void partialFailure() {
    auto s = defaults();
    s.uart[1] = {9600, 5, 6, true};
    s.gnssChannel = 2;
    partialBegin = true;
    initializeUarts(s, 0);
    assert(driver[1].installed && !serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    partialBegin = false;
    assert(!prepareGnssUart(s) && Serial1.begins == 1);
}

void observation() {
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, true};
    s.tncEnabled = true; s.tncChannel = 2; s.tncMode = 2;
    s.atChannel = 2;
    initializeUarts(s, 0);
    reentrantSettings = s;
    whileObserve = [] {
        assert(serialPort(reentrantSettings, SerialRole::At, UartDirection::Rx));
    };
    assert(serialPort(s, SerialRole::Tnc, UartDirection::Tx));
    s.uart[1].tx = 7;
    assert(serialPort(s, SerialRole::Tnc, UartDirection::Tx).status == SerialStatus::PendingReboot);
    driver[1].baud++;
    assert(serialPort(s, SerialRole::Tnc, UartDirection::Tx).status == SerialStatus::NotReady);
    driver[1].baud--;
    s.uart[1].tx = 17;
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Tx));
}

void inactiveTnc() {
    auto s = defaults();
    s.uart[1] = {9600, 5, 6, true};
    s.tncEnabled = true; s.tncMode = 4; s.tncChannel = 2;
    s.gnssChannel = 2;
    s.atChannel = 1;
    s.uart[0] = {9600, 3, 1, true};
    initializeUarts(s, 0);
    initializeTerminalTimeout(s);
    assert(Serial1.timeoutMs == 1000);
    assert(serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Rx));
    assert(serialPort(s, SerialRole::At, UartDirection::Rx));
}

void inactiveIdle() {
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, true};
    s.tncEnabled = true; s.tncMode = 4; s.tncChannel = 2;
    initializeUarts(s, 0);
    initializeTerminalTimeout(s);
    assert(Serial1.timeoutMs == 10);
    s.tncMode = 1;
    assert(serialPort(s, SerialRole::Tnc, UartDirection::Rx));
}

void yaesu() {
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, true};
    s.tncEnabled = true; s.tncMode = 3; s.tncChannel = 2;
    initializeUarts(s, 0);
    initializeTerminalTimeout(s);
    assert(Serial1.timeoutMs == 10);
    assert(serialPort(s, SerialRole::Tnc, UartDirection::Rx));
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::RxTx));
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Tx));
}

void diagnostics() {
    auto s = defaults();
    s.uart[0] = {9600, 44, 43, true};
    initializeUarts(s, 0);
    assert(consoleStream() == &Serial);
    s.gnssChannel = 1;
    assert(static_cast<bool>(serialPort(s, SerialRole::Gnss, UartDirection::Rx)) ==
           bool(ARDUINO_USB_CDC_ON_BOOT));
}

void debugConflict() {
    auto s = defaults();
    s.uart[0] = {9600, 44, 43, true};
    s.modbusChannel = 1;
    initializeUarts(s, 0);
    debugPort = 0;
    ModbusLease lease(s, -1);
    assert(!lease);
}

void foreign() {
    auto s = defaults();
    s.uart[1] = {9600, 5, 6, true};
    pins[6].type = ESP32_BUS_TYPE_GPIO;
    s.gnssChannel = 2;
    initializeUarts(s, 0);
    assert(!Serial1.begins && pinWrites == 0);
    assert(!prepareGnssUart(s));
    assert(pins[6].type == ESP32_BUS_TYPE_GPIO);
}

void transferBlocked() {
    auto s = defaults();
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, true};
    s.gnssChannel = 2;
    driver[0].installed = true;
    initializeUarts(s, 0);
    assert(!Serial1.begins && pinWrites == 0);
}

void autodetect() {
    auto s = defaults();
    s.uart[1] = {0, 5, 6, true};
    s.gnssChannel = 2;
    initializeUarts(s, 0);
    const auto prepared = prepareGnssUart(s);
    assert(prepared && prepared.effectiveBaud == 4800);
    assert(serialPort(s, SerialRole::Gnss, UartDirection::Rx).effectiveBaud == 4800);
}

void boardGuard() {
#ifdef T_BEAM_S3_1W
    auto s = defaults();
    s.uart[1] = {9600, 5, -1, false};
    s.gnssChannel = 2;
    s.externalUart = 2;
    const ExternalUart wiring = modem(11, 12, 6, 921600);
    s.uart[0] = {9600, 44, 43, true};
    s.modbusChannel = 1;
    initializeUarts(s, 0, wiring);
    assert(!externalUartApproved(2, wiring));
    assert(prepareGnssUart(s));
    ModbusLease de5(s, 5);
    ModbusLease de6(s, 6);
    assert(!de5 && !de6);
#endif
}

void aliasTimeout() {
    auto s = defaults();
    s.uart[0] = {9600, 44, 43, true};
    s.tncEnabled = true; s.tncMode = 2; s.tncChannel = 1;
    initializeUarts(s, 0);
    initializeTerminalTimeout(s);
#if ARDUINO_USB_MODE
    assert(Serial.timeoutMs == 10);
#if ARDUINO_USB_CDC_ON_BOOT
    assert(Serial0.timeoutMs == 1000);
#endif
#else
    assert(Serial.timeoutMs == 1000);
#endif
}

void conflictAdmission() {
#if SOC_UART_HP_NUM == 3
    auto s = defaults();
    s.uart[0] = {9600, 44, 43, true};
    s.uart[1] = {9600, 12, 13, true};
    s.uart[2] = {9600, 13, 14, true};
    s.gnssChannel = 2;
    s.tncEnabled = true; s.tncChannel = 3; s.tncMode = 2;
    s.modbusChannel = 1;
    initializeUarts(s, 0);
    assert(!Serial1.begins && !Serial2.begins);
    const auto writes = pinWrites;
    { ModbusLease lease(s, 13); assert(!lease); }
    assert(!prepareGnssUart(s));
    s.gnssChannel = 3; s.tncChannel = 2;
    assert(!prepareGnssUart(s));
    assert(!Serial1.begins && !Serial2.begins && pinWrites == writes);
    // No controller or driver was reserved on either conflicting port.
    s.uart[1].enabled = false;
    s.tncEnabled = false;
    assert(prepareGnssUart(s));
    assert(!Serial1.begins && Serial2.begins == 1);
    // A pending remap of an already reserved port is not a new pin claim.
    s.uart[2].tx = 15;
    if (ARDUINO_USB_CDC_ON_BOOT) {
        ModbusLease allowed(s, 15);
        assert(allowed);
    }
#endif
}

void inactivePeer(bool at) {
#if SOC_UART_HP_NUM == 3
    auto s = defaults();
    s.uart[1] = {9600, 12, 13, true};
    s.uart[2] = {9600, 13, 14, false};
    s.tncEnabled = true; s.tncChannel = 2; s.tncMode = 2;
    if (at)
        s.atChannel = 3;
    else
        s.modbusChannel = 3;
    initializeUarts(s, 0);
    assert(Serial1.begins == 1 && !Serial2.begins);
    assert(serialPort(s, SerialRole::Tnc, UartDirection::Tx));
    s.modbusChannel = 0; s.atChannel = 0; s.gnssChannel = 3;
    assert(!prepareGnssUart(s));
    assert(!Serial2.begins);
#else
    (void)at;
#endif
}

void futureGnssPeer() {
#if SOC_UART_HP_NUM == 3
    auto s = defaults();
    s.uart[1] = {9600, 12, 13, true};
    s.uart[2] = {9600, 13, 14, false};
    s.tncEnabled = true; s.tncChannel = 2; s.tncMode = 2;
    s.gnssChannel = 3;
    initializeUarts(s, 0);
    assert(!Serial1.begins && !Serial2.begins);
    assert(!prepareGnssUart(s));
#endif
}

void prospectiveDe() {
#if SOC_UART_HP_NUM == 3
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, true};
    s.modbusChannel = 2;
    initializeUarts(s, 0);
    s.uart[2] = {9600, 12, 13, true};
    const auto writes = pinWrites;
    { ModbusLease lease(s, 13); assert(!lease); }
    assert(pinWrites == writes);
    { ModbusLease lease(s, -1); assert(lease); }
    s.uart[2].enabled = false;
    { ModbusLease lease(s, 13); assert(lease); }
#endif
}

void dedicatedBoot() {
#ifdef T_BEAM_S3_1W
    auto s = defaults();
    s.uart[1] = {9600, 5, 6, true};
    s.modbusChannel = 2;
    initializeUarts(s, 0);
    ModbusLease lease(s, -1);
    assert(!lease && !Serial1.begins && pinWrites == 0);
    s.modbusChannel = 0; s.gnssChannel = 2;
    assert(prepareGnssUart(s));
#endif
}

void dedicatedLate() {
#ifdef T_BEAM_S3_1W
    auto s = defaults();
    s.uart[1] = {9600, 5, 6, true};
    s.tncEnabled = true; s.tncMode = 4; s.tncChannel = 2;
    initializeUarts(s, 0);
    assert(Serial1.begins == 1);
    initializeTerminalTimeout(s);
    assert(Serial1.timeoutMs == 1000);
    s.tncMode = 2; s.atChannel = 2;
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Rx));
    assert(!serialPort(s, SerialRole::At, UartDirection::Rx));
    s.tncEnabled = false; s.atChannel = 0; s.modbusChannel = 2;
    { ModbusLease lease(s, -1); assert(!lease); }
    s.modbusChannel = 0; s.gnssChannel = 2;
    assert(prepareGnssUart(s) && Serial1.begins == 1);
#endif
}

void dedicatedPartial(bool tx) {
#ifdef T_BEAM_S3_1W
    auto s = defaults();
    s.uart[1] = tx ? UartSettings{9600, 16, 6, true} : UartSettings{9600, 5, 16, true};
    s.tncEnabled = true; s.tncMode = 2; s.tncChannel = 2;
    s.gnssChannel = 2;
    initializeUarts(s, 0);
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Rx));
    s.gnssChannel = 0;
    assert(!serialPort(s, SerialRole::Tnc, UartDirection::Rx));
    s.tncEnabled = false; s.gnssChannel = 2;
    assert(prepareGnssUart(s));
#else
    (void)tx;
#endif
}

void htPrepare(bool enabled, bool terminal) {
#ifdef APRS_LORA_HT
    auto s = defaults();
    debugPort = 0;
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, enabled};
    s.gnssChannel = 2;
    if (terminal) {
        s.uart[2] = {9600, 12, 13, true};
        s.tncEnabled = true; s.tncChannel = 3; s.tncMode = 2;
        s.atChannel = 4;
    }
    initializeUarts(s, 0);
    assert(Serial1.begins == (enabled ? 1 : 0));
    const auto port = prepareGnssUart(s);
    assert(port.stream == &Serial1 && port.effectiveBaud == 9599);
    assert(Serial1.begins == 1 && Serial0.begins == 0);
    assert(driver[0].rx == -1 && driver[0].tx == -1 && !driver[0].installed);
    assert(pins[SOC_RX0].owner == 1 && pins[SOC_TX0].owner == 1);
    if (terminal) {
        assert(serialPort(s, SerialRole::Tnc, UartDirection::Tx).stream == &Serial2);
        if (!ARDUINO_USB_CDC_ON_BOOT)
            assert(!serialPort(s, SerialRole::At, UartDirection::Rx));
    }
#else
    (void)enabled;
    (void)terminal;
#endif
}

void htLate() {
#ifdef APRS_LORA_HT
    auto s = defaults();
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, false};
    initializeUarts(s, 0);
    s.gnssChannel = 2;
    assert(!prepareGnssUart(s));
    assert(!Serial1.begins && pinWrites == 0);
#endif
}

void htLatePrebound() {
#ifdef APRS_LORA_HT
    auto s = defaults();
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, false};
    s.gnssChannel = 2;
    initializeUarts(s, 0);
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    assert(!prepareGnssUart(s));
    assert(!Serial1.begins && pinWrites == 0);
#endif
}

void htBootLegacy() {
#ifdef APRS_LORA_HT
    auto s = defaults();
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, true};
    s.tncEnabled = true; s.tncMode = 2; s.tncChannel = 2;
    initializeUarts(s, 0);
    assert(Serial1.begins == 1);
    assert(serialPort(s, SerialRole::Tnc, UartDirection::Rx));
#endif
}

void htBlock(bool enabled, bool ppp, bool active) {
#ifdef APRS_LORA_HT
    auto s = defaults();
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[0].enabled = enabled; // Even an invalid UART0 setup blocks transfer.
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, false};
    s.gnssChannel = 2;
    if (ppp)
        s.externalUart = 2;
    initializeUarts(s, 0, modem(SOC_RX0, -1, -1, 921600));
    if (active)
        driver[0].installed = true; // Recheck after setup approval.
    assert(!prepareGnssUart(s));
    assert(!Serial1.begins && pinWrites == 0);
#else
    (void)enabled;
    (void)ppp;
    (void)active;
#endif
}

void htInvalidPppBoot() {
#ifdef APRS_LORA_HT
    auto s = defaults();
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, true};
    s.gnssChannel = 2;
    s.externalUart = 2;
    initializeUarts(s, 0, modem(SOC_RX0, -1, -1, 921600));
    assert(!Serial1.begins && !prepareGnssUart(s));
    assert(pinWrites == 0);
#endif
}

void htPppOwner() {
#if defined(APRS_LORA_HT) && ARDUINO_USB_CDC_ON_BOOT
    auto s = defaults();
    attach(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0);
    attach(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
    s.uart[1] = {9600, SOC_RX0, SOC_TX0, true};
    s.gnssChannel = 2;
    s.externalUart = 0;
    ExternalUart wiring = modem(12, 13, -1, 921600);
    initializeUarts(s, 0, wiring);
    assert(externalUartApproved(0, wiring));
    assert(!Serial1.begins && !prepareGnssUart(s));
    assert(pinWrites == 0);
#endif
}

constexpr uint64_t gpioMask(int pin) {
    return uint64_t{1} << pin;
}

void exclusionMask() {
    static_assert(!std::is_copy_constructible_v<UartPinExclusion>);
    static_assert(!std::is_copy_assignable_v<UartPinExclusion>);
    static_assert(!std::is_move_constructible_v<UartPinExclusion>);
    static_assert(!std::is_move_assignable_v<UartPinExclusion>);
    initializeUarts(defaults(), gpioMask(4) | gpioMask(14));
    const auto accesses = pinAccesses;
    // A failed multi-pin request must leave every valid bit available.
    for (const uint64_t mask : {uint64_t{0}, gpioMask(24), gpioMask(49),
                                gpioMask(63), gpioMask(24) | gpioMask(14)}) {
        UartPinExclusion invalid(mask);
        assert(!invalid);
    }
    {
        UartPinExclusion first(gpioMask(4) | gpioMask(14));
        assert(first);
        {
            UartPinExclusion overlap(gpioMask(14) | gpioMask(0));
            assert(!overlap);
        }
        UartPinExclusion independent(gpioMask(0) | gpioMask(34));
        assert(independent);
        std::thread concurrent([] {
            UartPinExclusion blocked(gpioMask(4));
            assert(!blocked);
            UartPinExclusion free(gpioMask(12));
            assert(free);
        });
        concurrent.join();
        UartPinExclusion stillHeld(gpioMask(14));
        assert(!stillHeld);
    }
    UartPinExclusion again(gpioMask(4) | gpioMask(14) | gpioMask(0) | gpioMask(34));
    assert(again && pinAccesses == accesses);
}

void exclusionReservations() {
    auto s = defaults();
    s.uart[0] = {9600, SOC_RX0, SOC_TX0, true};
    s.uart[1] = {9600, 16, 17, false};
    s.gnssChannel = 2;
#if SOC_UART_HP_NUM == 2 && SOC_UART_NUM == 3
    s.uart[2] = {9600, LP_RX0, LP_TX0, true};
#else
    s.uart[2] = {9600, 11, 12, true};
#endif
    initializeUarts(s, 0);
    assert(Serial0.begins == 1 && Serial1.begins == 0);
    const auto accesses = pinAccesses;
    // A desired remap cannot release either pin of the original reservation.
    s.uart[1].rx = 18;
    for (int pin : {SOC_RX0, SOC_TX0, 16, 17}) {
        UartPinExclusion blocked(gpioMask(pin));
        assert(!blocked);
    }
    UartPinExclusion desired(gpioMask(18));
    assert(desired);
    UartPinExclusion thirdPins(gpioMask(s.uart[2].rx) | gpioMask(s.uart[2].tx));
#if SOC_UART_NUM == 3 && (SOC_UART_HP_NUM == 3 || ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3,3,6))
    assert(!thirdPins && Serial2.begins == 1);
#else
    assert(thirdPins && Serial2.begins == 0);
#endif
    assert(pinAccesses == accesses);
    s.uart[1].rx = 16;
    assert(prepareGnssUart(s) && Serial1.begins == 1);
}

void exclusionFailed(bool partial) {
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, true};
    s.gnssChannel = 2;
    failBegin = !partial;
    partialBegin = partial;
    whileBegin = [] {
        const auto accesses = pinAccesses;
        UartPinExclusion rx(gpioMask(16));
        UartPinExclusion tx(gpioMask(17));
        UartPinExclusion other(gpioMask(18));
        assert(!rx && !tx && other && pinAccesses == accesses);
    };
    initializeUarts(s, 0);
    assert(Serial1.begins == 1 && !serialPort(s, SerialRole::Gnss, UartDirection::Rx));
    clearPin(16);
    clearPin(17);
    assert(pins[16].type == ESP32_BUS_TYPE_INIT && pins[17].type == ESP32_BUS_TYPE_INIT);
    // The reservation outlives both failed verification and pin detachment.
    const auto accesses = pinAccesses;
    UartPinExclusion rx(gpioMask(16));
    UartPinExclusion tx(gpioMask(17));
    assert(!rx && !tx && pinAccesses == accesses);
}

void exclusionDemand() {
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, false};
    initializeUarts(s, 0);
    s.gnssChannel = 2;
    const auto writes = pinWrites;
    const auto accesses = pinAccesses;
    for (int pin : {16, 17}) {
        UartPinExclusion held(gpioMask(pin) | gpioMask(18));
        assert(held);
        assert(prepareGnssUart(s).status == SerialStatus::Conflict);
        assert(!Serial1.begins && pinWrites == writes && pinAccesses == accesses);
    }
    assert(prepareGnssUart(s) && Serial1.begins == 1);
    UartPinExclusion rx(gpioMask(16));
    UartPinExclusion tx(gpioMask(17));
    assert(!rx && !tx);
}

void exclusionModbus() {
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, true};
    s.modbusChannel = 2;
    initializeUarts(s, 0);
    {
        UartPinExclusion held(gpioMask(14) | gpioMask(15));
        assert(held);
        const auto accesses = pinAccesses;
        ModbusLease blocked(s, 15);
        assert(!blocked && pinAccesses == accesses);
        ModbusLease noDe(s, -1);
        assert(noDe);
    }
    // DE is reserved before the serial observation or the output setup.
    whileObserve = [] {
        assert(pins[15].type == ESP32_BUS_TYPE_INIT);
        UartPinExclusion blocked(gpioMask(15));
        assert(!blocked);
    };
    {
        ModbusLease lease(s, 15);
        assert(lease);
        lease.setTransmit(true);
        const auto accesses = pinAccesses;
        {
            UartPinExclusion busy(gpioMask(15) | gpioMask(14));
            assert(!busy);
        }
        UartPinExclusion free(gpioMask(14));
        UartPinExclusion stillHeld(gpioMask(15));
        assert(free && !stillHeld && pinAccesses == accesses && pins[15].level == HIGH);
    }
    assert(pins[15].type == ESP32_BUS_TYPE_INIT);
    { UartPinExclusion available(gpioMask(15)); assert(available); }
    // A DE request rejected during hardware admission must release its claim.
    pins[15].type = ESP32_BUS_TYPE_GPIO;
    { ModbusLease lease(s, 15); assert(!lease); }
    UartPinExclusion released(gpioMask(15));
    assert(released);
}

void exclusionPpp() {
    auto s = defaults();
    s.externalUart = 1;
    const ExternalUart wiring = modem(11, 12, 13, 921600);
    // The boot admission checks must run with PPP already holding the pins.
    whilePinAccess = [] {
        const auto accesses = pinAccesses;
        UartPinExclusion rx(gpioMask(11));
        UartPinExclusion tx(gpioMask(12));
        UartPinExclusion reset(gpioMask(13));
        UartPinExclusion other(gpioMask(14));
        assert(!rx && !tx && !reset && other && pinAccesses == accesses);
    };
    initializeUarts(s, 0, wiring);
    assert(!whilePinAccess);
    assert(externalUartApproved(1, wiring, true));
    for (int pin : {11, 12, 13}) {
        const auto accesses = pinAccesses;
        UartPinExclusion blocked(gpioMask(pin));
        assert(!blocked && pinAccesses == accesses);
    }
    UartPinExclusion free(gpioMask(14));
    assert(free);
    attach(11, ESP32_BUS_TYPE_PPP_RX, -1);
    attach(12, ESP32_BUS_TYPE_PPP_TX, -1);
    driver[1].installed = true;
    assert(externalUartApproved(1, wiring));
    UartPinExclusion active(gpioMask(11) | gpioMask(12) | gpioMask(13));
    assert(!active);
}

void exclusionBoot() {
    auto s = defaults();
    s.externalUart = 1;
    s.uart[0] = {9600, SOC_RX0, SOC_TX0, true};
    const ExternalUart wiring = modem(11, 12, 13, 921600);
    {
        UartPinExclusion held(gpioMask(13) | gpioMask(SOC_RX0));
        assert(held);
        const auto accesses = pinAccesses;
        initializeUarts(s, 0, wiring);
        assert(pinAccesses == accesses);
        assert(!externalUartApproved(1, wiring) && !Serial0.begins && !pinWrites);
        UartPinExclusion stillHeld(gpioMask(13));
        assert(!stillHeld);
    }
    UartPinExclusion released(gpioMask(11) | gpioMask(12) | gpioMask(13) |
                              gpioMask(SOC_RX0) | gpioMask(SOC_TX0));
    assert(released);
}

void exclusionPppFailure() {
    auto s = defaults();
    s.externalUart = 1;
    const ExternalUart wiring = modem(11, 12, 13, 921600);
    pins[11].type = ESP32_BUS_TYPE_GPIO;
    whilePinAccess = [] {
        UartPinExclusion busy(gpioMask(12) | gpioMask(13));
        assert(!busy);
    };
    initializeUarts(s, 0, wiring);
    assert(!whilePinAccess && !externalUartApproved(1, wiring));
    assert(pins[11].type == ESP32_BUS_TYPE_GPIO && !pinWrites && !Serial1.begins);
    UartPinExclusion released(gpioMask(11) | gpioMask(12) | gpioMask(13));
    assert(released);
}

void pinSetReservation() {
    static constexpr UartPinSet empty;
    static_assert(empty.mask() == 0);
    static_assert(sizeof(UartPinSet) == sizeof(uint64_t));
    static_assert(std::is_trivially_destructible_v<UartPinSet>);
    static_assert(!std::is_copy_constructible_v<UartPinSet>);
    static_assert(!std::is_copy_assignable_v<UartPinSet>);
    static_assert(!std::is_move_constructible_v<UartPinSet>);
    static_assert(!std::is_move_assignable_v<UartPinSet>);
    initializeUarts(defaults(), gpioMask(4) | gpioMask(14));
    const auto accesses = pinAccesses;
    UartPinSet first;
    UartPinSet second;
    assert(!first.reserve(0));
    assert(first.reserve(gpioMask(4) | gpioMask(14)));
    assert(first.reserve(gpioMask(4)));
    assert(first.reserve(gpioMask(4) | gpioMask(12)));
    const auto original = gpioMask(4) | gpioMask(12) | gpioMask(14);
    assert(first.mask() == original);
    assert(!first.reserve(gpioMask(4) | gpioMask(63) | gpioMask(16)));
    assert(first.mask() == original);
    assert(second.reserve(gpioMask(16) | gpioMask(17)));
    assert(!first.reserve(gpioMask(12) | gpioMask(16) | gpioMask(18)));
    assert(first.mask() == original);
    assert(second.reserve(gpioMask(18)));
    first.release(0);
    first.release(gpioMask(16) | gpioMask(63));
    assert(first.mask() == original);
    {
        UartPinExclusion blocked(gpioMask(17));
        assert(!blocked);
        UartPinExclusion free(gpioMask(19));
        assert(free);
        assert(!first.reserve(gpioMask(14) | gpioMask(19)));
        assert(first.mask() == original);
    }
    // Releasing another owner's bits must leave their claims intact.
    first.release(gpioMask(4) | gpioMask(17));
    assert(first.mask() == (gpioMask(12) | gpioMask(14)));
    assert(!first.reserve(gpioMask(17)));
    assert(first.reserve(gpioMask(4) | gpioMask(19)));
    second.release(second.mask());
    assert(second.mask() == 0);
    assert(first.reserve(gpioMask(17)));
    first.release(first.mask());
    assert(first.mask() == 0);
    UartPinExclusion free(original | gpioMask(16) | gpioMask(17) | gpioMask(18) | gpioMask(19));
    assert(free && pinAccesses == accesses);
}

void pinSetGnss() {
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, false};
    initializeUarts(s, 0);
    UartPinSet adc;
    assert(adc.reserve(gpioMask(16) | gpioMask(17)));
    // The ADC binding persists between conversions and owns its GPIO tags.
    pins[16].type = pins[17].type = ESP32_BUS_TYPE_GPIO;
    s.gnssChannel = 2;
    const auto accesses = pinAccesses;
    assert(prepareGnssUart(s).status == SerialStatus::Conflict);
    assert(!Serial1.begins && pinAccesses == accesses);
    clearPin(16);
    adc.release(gpioMask(16));
    assert(prepareGnssUart(s).status == SerialStatus::Conflict);
    assert(!Serial1.begins && pinAccesses == accesses + 1);
    clearPin(17);
    adc.release(gpioMask(17));
    assert(prepareGnssUart(s) && Serial1.begins == 1);
    const auto after = pinAccesses;
    assert(!adc.reserve(gpioMask(16) | gpioMask(18)));
    assert(adc.mask() == 0 && pinAccesses == after);
    assert(adc.reserve(gpioMask(18)));
    adc.release(adc.mask());
}

void pinSetModbus() {
    auto s = defaults();
    s.uart[1] = {9600, 16, 17, true};
    s.modbusChannel = 2;
    initializeUarts(s, 0);
    UartPinSet adc;
    assert(adc.reserve(gpioMask(14) | gpioMask(15)));
    const auto accesses = pinAccesses;
    { ModbusLease blocked(s, 15); assert(!blocked && pinAccesses == accesses); }
    adc.release(gpioMask(15));
    {
        ModbusLease lease(s, 15);
        assert(lease);
        assert(!adc.reserve(gpioMask(14) | gpioMask(15) | gpioMask(18)));
        assert(adc.mask() == gpioMask(14));
        UartPinExclusion free(gpioMask(18));
        assert(free);
    }
    assert(adc.reserve(gpioMask(15) | gpioMask(18)));
    adc.release(adc.mask());
}

// Without a driver nothing is reserved, and still no other user gets its controller.
void externalUnclaimed() {
    auto s = defaults();
    s.externalUart = 1;
    s.uart[1] = {9600, 5, 6, true};
    initializeUarts(s, 0);
    assert(!externalUartApproved(1, {}));
    assert(!Serial1.begins);
}

// A TNC2 line of 299 bytes and CR that the host writes at once, before the task reads.
// debugReport: the core begins the console ahead of setup() when CORE_DEBUG_LEVEL asks.
static void consoleReceive(bool debugReport, bool noMemory) {
    auto s = defaults();
    Serial.rxNoMemory = noMemory;
    initVariant();
#if ARDUINO_USB_CDC_ON_BOOT
    if (debugReport)
        Serial.begin(115200);
    initializeUarts(s, 0);
    Serial.hostWrite(std::string(299, 'x') + "\r");
    if (noMemory) {
        assert(Serial.rxResizes == 1 && Serial.rxCapacity == 256 && Serial.received.size() == 256);
        return;
    }
    assert(Serial.received.size() == 300 && Serial.received.back() == '\r');
    assert(Serial.rxResizes == 1);
    // Bursts beyond the queue are still dropped.
    for (int i = 0; i < 3; ++i)
        Serial.hostWrite(std::string(299, 'x') + "\r");
    assert(Serial.received.size() == 1024);
#else
    (void)debugReport;
    initializeUarts(s, 0);
    assert(Serial0.rxResizes == 0 && Usb.rxResizes == 0);
#endif
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const char *name = argv[1];
    if (!strcmp(name, "rx")) rxOnly();
    else if (!strcmp(name, "terminal")) terminal();
    else if (!strcmp(name, "conflict")) conflict();
    else if (!strcmp(name, "demand")) onDemand();
    else if (!strcmp(name, "failure")) firstFailure();
    else if (!strcmp(name, "ppp")) ppp();
    else if (!strcmp(name, "ppp_failed")) pppFailed();
    else if (!strcmp(name, "external_no_driver")) externalNoDriver();
    else if (!strcmp(name, "external_unclaimed")) externalUnclaimed();
    else if (!strcmp(name, "modbus")) modbus();
    else if (!strcmp(name, "prebound")) prebound();
    else if (!strcmp(name, "prebound_modbus")) preboundModbus(2);
#if SOC_UART_HP_NUM > 2
    else if (!strcmp(name, "prebound_modbus_third")) preboundModbus(3);
#else
    else if (!strcmp(name, "prebound_modbus_third")) return 0;
#endif
    else if (!strcmp(name, "implicit")) implicitPin();
    else if (!strcmp(name, "bad")) badProfiles();
    else if (!strcmp(name, "overlap")) overlap();
    else if (!strcmp(name, "third")) third();
    else if (!strcmp(name, "console_queue")) consoleReceive(false, false);
    else if (!strcmp(name, "console_queue_debug")) consoleReceive(true, false);
    else if (!strcmp(name, "console_queue_no_memory")) consoleReceive(false, true);
    else if (!strcmp(name, "partial")) partialFailure();
    else if (!strcmp(name, "observation")) observation();
    else if (!strcmp(name, "inactive")) inactiveTnc();
    else if (!strcmp(name, "inactive_idle")) inactiveIdle();
    else if (!strcmp(name, "yaesu")) yaesu();
    else if (!strcmp(name, "diagnostics")) diagnostics();
    else if (!strcmp(name, "debug")) debugConflict();
    else if (!strcmp(name, "foreign")) foreign();
    else if (!strcmp(name, "transfer_blocked")) transferBlocked();
    else if (!strcmp(name, "autodetect")) autodetect();
    else if (!strcmp(name, "board_guard")) boardGuard();
    else if (!strcmp(name, "alias_timeout")) aliasTimeout();
    else if (!strcmp(name, "conflict_admission")) conflictAdmission();
    else if (!strcmp(name, "inactive_at")) inactivePeer(true);
    else if (!strcmp(name, "inactive_modbus")) inactivePeer(false);
    else if (!strcmp(name, "future_gnss_peer")) futureGnssPeer();
    else if (!strcmp(name, "prospective_de")) prospectiveDe();
    else if (!strcmp(name, "dedicated_boot")) dedicatedBoot();
    else if (!strcmp(name, "dedicated_late")) dedicatedLate();
    else if (!strcmp(name, "dedicated_partial_rx")) dedicatedPartial(false);
    else if (!strcmp(name, "dedicated_partial_tx")) dedicatedPartial(true);
    else if (!strcmp(name, "ht_disabled")) htPrepare(false, false);
    else if (!strcmp(name, "ht_terminal")) htPrepare(true, true);
    else if (!strcmp(name, "ht_disabled_terminal")) htPrepare(false, true);
    else if (!strcmp(name, "ht_late")) htLate();
    else if (!strcmp(name, "ht_late_prebound")) htLatePrebound();
    else if (!strcmp(name, "ht_boot_legacy")) htBootLegacy();
    else if (!strcmp(name, "ht_uart0_enabled")) htBlock(true, false, false);
    else if (!strcmp(name, "ht_ppp_invalid")) htBlock(false, true, false);
    else if (!strcmp(name, "ht_driver_active")) htBlock(false, false, true);
    else if (!strcmp(name, "ht_ppp_owner")) htPppOwner();
    else if (!strcmp(name, "ht_ppp_invalid_boot")) htInvalidPppBoot();
    else if (!strcmp(name, "exclusion_mask")) exclusionMask();
    else if (!strcmp(name, "exclusion_reservations")) exclusionReservations();
    else if (!strcmp(name, "exclusion_failed")) exclusionFailed(false);
    else if (!strcmp(name, "exclusion_unverified")) exclusionFailed(true);
    else if (!strcmp(name, "exclusion_demand")) exclusionDemand();
    else if (!strcmp(name, "exclusion_modbus")) exclusionModbus();
    else if (!strcmp(name, "exclusion_ppp")) exclusionPpp();
    else if (!strcmp(name, "exclusion_boot")) exclusionBoot();
    else if (!strcmp(name, "exclusion_ppp_failure")) exclusionPppFailure();
    else if (!strcmp(name, "pin_set_reservation")) pinSetReservation();
    else if (!strcmp(name, "pin_set_gnss")) pinSetGnss();
    else if (!strcmp(name, "pin_set_modbus")) pinSetModbus();
    else assert(false);
}
