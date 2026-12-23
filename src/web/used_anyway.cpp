#include "used_anyway.h"

#include "board/i2c.h"
#include "config.h"
#include "config/serial_settings.h"
#include "network/wifi.h"
#include <cstring>

namespace fw::web {

const char *usedAnyway(const char *key, unsigned row)
{
    if (!std::strcmp(key, "uart"))
    {
        const auto serial = settings::serialSettings();
        // The modem has pins and a speed of its own. See admitGnssUart() for UART 1 and 2.
        if (serial.externalUart == static_cast<int>(row))
            return "modem";
        return row && serial.gnssChannel == static_cast<int>(row) + 1 ? "gnss" : nullptr;
    }
    if (!std::strcmp(key, "i2c") && !row)
    {
        if (board::primaryI2cEnabled(false, false))
            return "power_chip";
        return board::primaryI2cEnabled(false, config.oled_enable) ? "display" : nullptr;
    }
    if (!std::strcmp(key, "wifi_own"))
    {
        if (wifiForceAP)
            return "power_on";
        return wifiModeEffective() & ~config.wifi_mode & WIFI_AP_FIX ? "always" : nullptr;
    }
    return nullptr;
}

} // namespace fw::web
