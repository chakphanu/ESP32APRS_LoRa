#pragma once

#include <stdint.h>

struct AX25Call { char call[7]; uint8_t ssid; };
struct AX25Msg { AX25Call src, dst; uint16_t len; uint8_t info[300]; };
