#pragma once
// The chip of the test: an ESP32-S3 with PSRAM whose numbers have every digit.
#include <Arduino.h>

struct MemoryChip
{
    unsigned getHeapSize() { return 4294967295U; }
    unsigned getFreeHeap() { return 4294967294U; }
    unsigned getMinFreeHeap() { return 4294967293U; }
    unsigned getMaxAllocHeap() { return 4294967292U; }
    unsigned getPsramSize() { return 4294967291U; }
    unsigned getFreePsram() { return 4294967290U; }
};
inline MemoryChip memoryChip;
#define ESP memoryChip
