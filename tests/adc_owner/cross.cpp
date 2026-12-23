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
    void *bus = nullptr; int8_t channel = -1;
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
bool failAdcClear = false;
void checkPin(int pin) {
    assert(!locked && pin >= 0 && pin < 49);
    ++pinAccesses;
}
void clearPin(int pin)
{
    checkPin(pin);
    auto &p = pins[pin];
    assert(p.type != ESP32_BUS_TYPE_ADC_ONESHOT);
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
    auto &d = driver[controller];
    if (rx < 0) rx = d.rx;
    if (tx < 0) tx = d.tx;
    if (d.rx >= 0 && rx != d.rx) clearPin(d.rx);
    if (d.tx >= 0 && tx != d.tx) clearPin(d.tx);
    attach(rx, ESP32_BUS_TYPE_UART_RX, controller);
    attach(tx, ESP32_BUS_TYPE_UART_TX, controller);
    d.baud = baud == 0 ? 4800 : baud - 1;
    d.installed = true;
    d.attached = true;
}
void HardwareSerial::begin(uint32_t baud) { assert(!locked && controller == 3 && baud == 115200); ++begins; }
HardwareSerial::operator bool() const { assert(!locked); return driver[controller].installed && driver[controller].attached; }
uint32_t HardwareSerial::baudRate() { assert(!locked); return driver[controller].baud; }
int uart_get_baudrate(uart_port_t controller, uint32_t *baud) {
    assert(!locked);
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
    if (type == ESP32_BUS_TYPE_ADC_ONESHOT) return pins[p].bus;
    if (type == ESP32_BUS_TYPE_PPP_RX || type == ESP32_BUS_TYPE_PPP_TX)
        return pins[p].owner == -1 ? &PPP : nullptr;
    return &pins[p];
}
const char *perimanGetPinBusExtraType(uint8_t p) { checkPin(p); return pins[p].tag; }
bool perimanSetPinBusExtraType(uint8_t p, const char *tag) { checkPin(p); pins[p].tag = tag; return true; }
SerialSettings defaults() {
    SerialSettings s{};
    s.externalUart = -1;
    for (auto &u : s.uart) u = {9600, -1, -1, false};
    return s;
}

#include <cstdio>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "adc_driver.h"
#include "board/adc.h"
#include "board/bus_pins.h"
using namespace fw::board;
peripheral_bus_deinit_cb_t callback;
bool perimanSetBusDeinit(peripheral_bus_type_t, peripheral_bus_deinit_cb_t cb) {callback = cb; return true;}
bool perimanPinIsValid(uint8_t pin) {return GPIO_IS_VALID_GPIO(pin);}
int8_t perimanGetPinBusChannel(uint8_t pin) {return pins[pin].channel;}
bool perimanSetPinBus(uint8_t pin, peripheral_bus_type_t t, void *bus, int8_t unit, int8_t channel) {
    auto &p = pins[pin];
    if (failAdcClear && p.type == ESP32_BUS_TYPE_ADC_ONESHOT && t == ESP32_BUS_TYPE_INIT)
        return false;
    if (p.bus && !callback(p.bus)) return false;
    p.type = t; p.bus = bus; p.owner = unit; p.channel = channel;
    return true;
}
BaseType_t xPortInIsrContext(){return pdFALSE;}
TaskHandle_t xTaskGetCurrentTaskHandle(){return &locked;}
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *s){return s;}
BaseType_t xSemaphoreTake(SemaphoreHandle_t m, TickType_t){return m->mutex.try_lock();}
BaseType_t xSemaphoreGive(SemaphoreHandle_t m){m->mutex.unlock(); return pdTRUE;}
uint64_t fw::board::reservedAdcPins(){return 0;}
bool fw::board::batteryGateAvailable(){return false;}
bool adc::resolve(uint16_t pin, Channel &out) {if(pin!=16)return false; out={ADC_UNIT_2, ADC_CHANNEL_5}; return true;}
bool adc::readChannel(Channel, bool, uint32_t &out){out=100;return true;}
void delay(uint32_t) { assert(false); }
esp_err_t gpio_config(const gpio_config_t *) { assert(false); return ESP_ERR_INVALID_ARG; }
int main(int argc, char **) {
    auto s = defaults();
    s.uart[1]={9600,16,17,false};
    initializeUarts(s,0);
    assert(initializeAdc());
    uint32_t out = 0;
    assert(setAdcInputs(1ULL<<16,0));
    assert(readAdcMillivolts(16,out));
    s.gnssChannel=2;
    if (argc > 1) {
        const unsigned accesses = pinAccesses;
        const auto early = prepareGnssUart(s);
        assert(!early && early.status == SerialStatus::Conflict && Serial1.begins == 0);
        assert(pinAccesses == accesses);
        // A failed tag clear must keep the reservation and still admit the
        // worker snapshot. GNSS can retry only after a successful release.
        failAdcClear = true;
        assert(setAdcInputs(0, 0));
        assert(pins[16].type == ESP32_BUS_TYPE_ADC_ONESHOT);
        const auto deferred = prepareGnssUart(s);
        assert(!deferred && deferred.status == SerialStatus::Conflict && Serial1.begins == 0);
        failAdcClear = false;
    }
    assert(setAdcInputs(0, 0));
    assert(pins[16].type == ESP32_BUS_TYPE_INIT);
    const auto gnss = prepareGnssUart(s);
    assert(gnss && Serial1.begins == 1);
    assert(prepareGnssUart(s) && Serial1.begins == 1);
    out = 99;
    assert(!readAdcMillivolts(16, out) && out == 99);
}
