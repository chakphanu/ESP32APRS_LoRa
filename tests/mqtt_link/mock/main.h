#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "config.h"

struct String : std::string
{
    using std::string::string;
};
inline void log_d(const char *, ...) {}
inline void log_w(const char *, ...) {}
inline struct Chip
{
    uint64_t getEfuseMac() { return 0x123456789abc; }
} ESP;
void delay(uint32_t ms);
uint32_t millis();

#define RF_CHANNEL 1
struct txQueueType { char Info[300]; };
bool pkgTxPush(const char *info, size_t length, int delay, uint8_t channel);
