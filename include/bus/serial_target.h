#pragma once

#include <Arduino.h>
#include "bus/serial_route.h"

namespace fw::bus {

inline constexpr SerialTraits kSerialTarget{
    SOC_UART_NUM,
    SOC_UART_HP_NUM,
#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
    true,
#else
    false,
#endif
    // Arduino 3.1.3 declares HardwareSerial globals for HP UARTs only.
    // Arduino 3.3.6 also declares them for the LP UART on ESP32-C6.
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 6)
    SOC_UART_NUM > 2
#else
    SOC_UART_HP_NUM > 2
#endif
};

} // namespace fw::bus
