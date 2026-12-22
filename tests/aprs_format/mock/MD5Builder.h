#pragma once

#include <Arduino.h>

// Not MD5: a deterministic digest with the interface of the core.
class MD5Builder
{
public:
    void begin() { state_ = 0xcbf29ce484222325ull; }
    void add(const uint8_t *data, size_t length)
    {
        while (length--)
            state_ = (state_ ^ *data++) * 0x100000001b3ull;
    }
    void add(const char *text) { add(reinterpret_cast<const uint8_t *>(text), strlen(text)); }
    void add(const String &text) { add(text.c_str()); }
    void calculate() {}
    void getBytes(uint8_t *out) const
    {
        for (int i = 0; i < 16; ++i)
            out[i] = uint8_t(state_ >> (i % 8 * 8)) ^ uint8_t(i * 29);
    }

private:
    uint64_t state_ = 0;
};
