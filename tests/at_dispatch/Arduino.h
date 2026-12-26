#pragma once

#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/time.h>
#include "WString.h"
#include "config_persistence.h"

#define HEX 16
#define log_d(...) ((void)0)
#define constrain(value, low, high) ((value) < (low) ? (low) : ((value) > (high) ? (high) : (value)))

struct MockESP
{
    uint64_t mac = 0x1234ABCDEF01ULL;
    uint64_t getEfuseMac() const { return mac; }
};

inline MockESP ESP;

inline void delay(unsigned long ms)
{
    assert(!fw::settings::editLocked && ms == 3000);
}
