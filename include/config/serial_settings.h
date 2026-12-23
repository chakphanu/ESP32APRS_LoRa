#pragma once

#include <stdint.h>

namespace fw::settings {

struct UartSettings
{
    uint32_t baud;
    int8_t rx;
    int8_t tx;
    bool enabled;
};

// Requested settings, independent of routing validation and driver readiness.
// UART indices are physical port numbers, including on two-port targets.
// GNSS and Modbus use channel 0 when disabled; otherwise preserve their
// signed channel. The external port uses -1 when disabled or omitted from the build, and
// preserves the full unsigned configuration value when enabled.
struct SerialSettings
{
    UartSettings uart[3];
    bool tncEnabled;
    int8_t tncChannel;
    int8_t tncMode;
    uint8_t atChannel;
    int8_t gnssChannel;
    int8_t modbusChannel;
    int16_t externalUart;
};

// Read the last complete publication without acquiring the configuration mutex.
SerialSettings serialSettings();

// Called by the settings owner in setup before consumers start, or while
// holding the configuration mutex after an edit or successful reload.
void publishSerialSettings();

} // namespace fw::settings
