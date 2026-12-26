#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include "config.h"

struct String : std::string
{
    using std::string::string;
};
inline std::mutex loggedMux;
inline std::string logged;
__attribute__((format(printf, 1, 2))) inline void log_d(const char *format, ...)
{
    char line[600];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    const std::lock_guard<std::mutex> lock(loggedMux);
    logged += line;
}
inline void log_w(const char *, ...) {}
inline struct Chip
{
    uint64_t getEfuseMac() { return 0x00AB00000001ULL; }
} ESP;
uint32_t millis();

#define RF_CHANNEL 1
struct txQueueType { char Info[300]; };
bool pkgTxPush(const char *info, size_t length, int delay, uint8_t channel);
