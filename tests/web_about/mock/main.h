#pragma once
// What the About page uses of include/main.h, and a chip with long numbers.
#include <cstdint>
#include <Arduino.h>
#include "config.h"
extern Configuration config;
const char RF_TYPE[2][7] = {"NONE", "SX1262"};
struct LongChip
{
    uint64_t getEfuseMac() { return 0x00AB00000001ULL; }
    const char *getChipModel() { return "ESP32-S3"; }
    int getChipRevision() { return 2; }
    unsigned getFlashChipSize() { return 4294967295U; }
    unsigned getFreePsram() { return 4294967295U; }
    unsigned getPsramSize() { return 4294967295U; }
};
inline LongChip longChip;
#define ESP longChip
