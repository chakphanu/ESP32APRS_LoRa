#pragma once
#include <cstdint>
enum { WIFI_IF_STA, WIFI_PROTOCOL_11B = 1, WIFI_PROTOCOL_11G = 2, WIFI_PROTOCOL_11N = 4, WIFI_PROTOCOL_LR = 8 };
inline int esp_wifi_get_protocol(int, uint8_t *out) { return *out = 15, 0; }
