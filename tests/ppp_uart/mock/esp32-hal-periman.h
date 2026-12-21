#pragma once
#include <stdint.h>

enum peripheral_bus_type_t {
    ESP32_BUS_TYPE_INIT, ESP32_BUS_TYPE_GPIO, ESP32_BUS_TYPE_PPP_TX,
    ESP32_BUS_TYPE_PPP_RX, ESP32_BUS_TYPE_UART_RX
};
void *perimanGetPinBus(uint8_t pin, peripheral_bus_type_t type);
peripheral_bus_type_t perimanGetPinBusType(uint8_t pin);
const char *perimanGetPinBusExtraType(uint8_t pin);
bool perimanSetPinBusExtraType(uint8_t pin, const char *type);
bool perimanClearPinBus(uint8_t pin);
