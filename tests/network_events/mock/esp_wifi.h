#pragma once
#include <atomic>

constexpr int WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA2_PSK = 3;
inline std::atomic<int> stationsLeft{0};
inline int esp_wifi_disconnect()
{
    ++stationsLeft;
    return 0;
}
