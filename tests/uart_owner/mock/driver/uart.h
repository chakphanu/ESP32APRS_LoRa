#pragma once
#include <cstdint>
enum uart_port_t { UART_NUM_0, UART_NUM_1, UART_NUM_2 };
bool uart_is_driver_installed(uart_port_t);
int uart_get_baudrate(uart_port_t, uint32_t *);
#define UART_BITRATE_MAX 5000000
