#pragma once
#include "config.h"
#include <ctime>
extern time_t systemUptime;


#ifdef TEST_FACTORY_CONFIG
#include "aprs/packet_type.h"
#include <cstdio>
#include <cstring>
#define WIFI_AP_FIX 1
#define WIFI_AP_STA_FIX 3
struct TestEsp {
    uint64_t getEfuseMac() const { return 0x123456789ABCULL; }
};
inline TestEsp ESP;
#endif
