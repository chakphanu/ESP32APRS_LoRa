#include "config/serial_settings.h"
#include "config.h"
#include <freertos/FreeRTOS.h>

namespace fw::settings {
namespace {

portMUX_TYPE serialMux = portMUX_INITIALIZER_UNLOCKED;
SerialSettings published{{}, false, 0, 0, 0, 0, 0, -1};

class SerialGuard
{
public:
    SerialGuard() { portENTER_CRITICAL(&serialMux); }
    ~SerialGuard() { portEXIT_CRITICAL(&serialMux); }
    SerialGuard(const SerialGuard &) = delete;
    SerialGuard &operator=(const SerialGuard &) = delete;
};

} // namespace

SerialSettings serialSettings()
{
    const SerialGuard guard;
    return published;
}

namespace {

// The UART of a driver outside the bus, which is the modem; -1 without one.
#ifdef PPPOS
int16_t externalUart() { return config.ppp_enable ? static_cast<int16_t>(config.ppp_serial) : int16_t{-1}; }
#else
int16_t externalUart() { return -1; }
#endif

} // namespace

void publishSerialSettings()
{
    const SerialSettings next{
        {
            {static_cast<uint32_t>(config.uart0_baudrate), config.uart0_rx_gpio,
             config.uart0_tx_gpio, config.uart0_enable},
            {static_cast<uint32_t>(config.uart1_baudrate), config.uart1_rx_gpio,
             config.uart1_tx_gpio, config.uart1_enable},
            {static_cast<uint32_t>(config.uart2_baudrate), config.uart2_rx_gpio,
             config.uart2_tx_gpio, config.uart2_enable},
        },
        config.ext_tnc_enable,
        config.ext_tnc_channel,
        config.ext_tnc_mode,
        config.at_cmd_uart,
        config.gnss_enable ? config.gnss_channel : int8_t{0},
        config.modbus_enable ? config.modbus_channel : int8_t{0},
        externalUart(),
    };
    const SerialGuard guard;
    published = next;
}

} // namespace fw::settings
