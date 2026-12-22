#pragma once
#include <cstdint>
// Numbers of a test, not random ones.
inline uint32_t esp_random()
{
    static uint32_t last = 1;
    return last = last * 1664525u + 1013904223u;
}
