// What is in use although its setting is off, for boards with other displays and chips.
#include "config.h"
#include "board/profile.h"
#include "config/serial_settings.h"
#include "network/wifi.h"
#include "used_anyway.h"
#include <cassert>
#include <cstring>
#include <iostream>

Configuration config;
bool wifiForceAP = false;
static bool alwaysOpen = false;
uint8_t wifiModeEffective() { return config.wifi_mode | (alwaysOpen || wifiForceAP ? WIFI_AP_FIX : 0); }

static bool is(const char *key, unsigned row, const char *user)
{
    const char *now = fw::web::usedAnyway(key, row);
    return user ? now && !std::strcmp(now, user) : !now;
}

int main()
{
    for (int8_t channel = 0; channel < 5; ++channel)
        for (const bool on : {false, true})
        {
            config.gnss_enable = on;
            config.gnss_channel = channel;
            fw::settings::publishSerialSettings();
            // The receiver does not start UART 0, and 4 is a server.
            assert(is("uart", 0, nullptr));
            assert(is("uart", 1, on && channel == 2 ? "gnss" : nullptr));
            assert(is("uart", 2, on && channel == 3 ? "gnss" : nullptr));
        }
    config.ppp_serial = 0;
    fw::settings::publishSerialSettings();
    assert(is("uart", 0, nullptr));
    config.ppp_enable = true;
    fw::settings::publishSerialSettings();
    assert(is("uart", 0, "modem") && is("uart", 1, nullptr));

#if FW_HAS_IP5306
    const char *const display = "power_chip", *const none = "power_chip";
#elif defined OLED
    const char *const display = "display", *const none = nullptr;
#else
    const char *const display = nullptr, *const none = nullptr;
#endif
    config.oled_enable = false;
    assert(is("i2c", 0, none) && is("i2c", 1, nullptr));
    config.oled_enable = true;
    assert(is("i2c", 0, display) && is("i2c", 1, nullptr));

    config.wifi_mode = WIFI_STA_FIX;
    assert(is("wifi_own", 0, nullptr));
    wifiForceAP = true;
    assert(is("wifi_own", 0, "power_on") && is("wifi", 0, nullptr) && is("wifi_station", 0, nullptr));
    wifiForceAP = false;
    config.wifi_mode = WIFI_AP_STA_FIX;
    assert(is("wifi_own", 0, nullptr));
    config.wifi_mode = WIFI_STA_FIX;
    alwaysOpen = true;
    assert(is("wifi_own", 0, "always"));
    std::cout << "Ports in use although off passed\n";
}
