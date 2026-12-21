#pragma once
#include <cstdint>
enum peripheral_bus_type_t {
    ESP32_BUS_TYPE_INIT, ESP32_BUS_TYPE_GPIO, ESP32_BUS_TYPE_UART_RX,
    ESP32_BUS_TYPE_UART_TX, ESP32_BUS_TYPE_PPP_RX, ESP32_BUS_TYPE_PPP_TX,
    ESP32_BUS_TYPE_OTHER
};
peripheral_bus_type_t perimanGetPinBusType(uint8_t);
int8_t perimanGetPinBusNum(uint8_t);
void *perimanGetPinBus(uint8_t, peripheral_bus_type_t);
const char *perimanGetPinBusExtraType(uint8_t);
bool perimanSetPinBusExtraType(uint8_t, const char *);
bool perimanClearPinBus(uint8_t);
