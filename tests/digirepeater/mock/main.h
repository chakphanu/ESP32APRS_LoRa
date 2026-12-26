#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <AX25.h>

#define RTC_DATA_ATTR

struct digiTLMType
{
    unsigned char RxPkts, TxPkts, DropRx, ErPkts;
};

struct Configuration
{
    char digi_mycall[10];
    uint8_t digi_ssid;
};
extern Configuration config;
