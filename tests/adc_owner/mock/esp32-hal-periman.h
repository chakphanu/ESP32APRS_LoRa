#pragma once

#include <stdint.h>
#include "soc/soc_caps.h"

enum peripheral_bus_type_t {
    ESP32_BUS_TYPE_INIT, ESP32_BUS_TYPE_GPIO, ESP32_BUS_TYPE_UART_RX,
    ESP32_BUS_TYPE_UART_TX, ESP32_BUS_TYPE_PPP_RX, ESP32_BUS_TYPE_PPP_TX,
    ESP32_BUS_TYPE_ADC_ONESHOT, ESP32_BUS_TYPE_ADC_CONT, ESP32_BUS_TYPE_OTHER,
    ESP32_BUS_TYPE_MAX
};
using peripheral_bus_deinit_cb_t = bool (*)(void *);

bool perimanPinIsValid(uint8_t pin);
bool perimanSetPinBus(uint8_t pin, peripheral_bus_type_t type, void *bus,
                     int8_t bus_num, int8_t bus_channel);
void *perimanGetPinBus(uint8_t pin, peripheral_bus_type_t type);
peripheral_bus_type_t perimanGetPinBusType(uint8_t pin);
int8_t perimanGetPinBusNum(uint8_t pin);
int8_t perimanGetPinBusChannel(uint8_t pin);
bool perimanSetBusDeinit(peripheral_bus_type_t type, peripheral_bus_deinit_cb_t cb);
bool perimanSetPinBusExtraType(uint8_t pin, const char *extra_type);
const char *perimanGetPinBusExtraType(uint8_t pin);
#define perimanClearPinBus(pin) perimanSetPinBus((pin), ESP32_BUS_TYPE_INIT, nullptr, -1, -1)
