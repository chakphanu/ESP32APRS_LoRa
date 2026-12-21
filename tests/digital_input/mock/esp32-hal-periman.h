#pragma once
#include <stdint.h>

enum peripheral_bus_type_t
{
    ESP32_BUS_TYPE_INIT,
    ESP32_BUS_TYPE_GPIO,
    ESP32_BUS_TYPE_ADC_ONESHOT,
    ESP32_BUS_TYPE_UART_RX
};

bool perimanPinIsValid(uint8_t pin);
peripheral_bus_type_t perimanGetPinBusType(uint8_t pin);
void *perimanGetPinBus(uint8_t pin, peripheral_bus_type_t type);
int8_t perimanGetPinBusNum(uint8_t pin);
int8_t perimanGetPinBusChannel(uint8_t pin);
bool perimanSetPinBus(uint8_t pin, peripheral_bus_type_t type, void *bus,
                      int8_t number, int8_t channel);
bool perimanClearPinBus(uint8_t pin);
