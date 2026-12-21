#pragma once
#include <cstdint>
enum peripheral_bus_type_t {
    ESP32_BUS_TYPE_INIT,
    ESP32_BUS_TYPE_GPIO,
    ESP32_BUS_TYPE_UART_TX,
    ESP32_BUS_TYPE_I2C_MASTER_SDA,
    ESP32_BUS_TYPE_I2C_MASTER_SCL,
    ESP32_BUS_TYPE_MAX
};
peripheral_bus_type_t perimanGetPinBusType(uint8_t);
int8_t perimanGetPinBusNum(uint8_t);
