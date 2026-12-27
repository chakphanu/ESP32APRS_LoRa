#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

using byte = uint8_t;

#define log_d(...) ((void)0)
#define log_e(...) ((void)0)
#define HEX 16
#define LSBFIRST 0
#define MSBFIRST 1
#define bitRead(value, bit) (((value) >> (bit)) & 1)
#define bitWrite(value, bit, on) ((value) = (on) ? (value) | 1u << (bit) : (value) & ~(1u << (bit)))
#define highByte(value) ((uint8_t)((value) >> 8))
#define lowByte(value) ((uint8_t)((value) & 0xff))
inline uint16_t word(uint8_t high, uint8_t low) { return uint16_t(high << 8 | low); }
inline uint16_t word(uint16_t value) { return value; }

// The clock moves with each look at it, so a library that waits comes to an end.
inline uint32_t nowMs = 0;
inline unsigned long millis() { return ++nowMs; }
inline void delay(unsigned long ms) { nowMs += ms; }

struct Stream {
    virtual ~Stream() = default;
    virtual int available() = 0;
    virtual int read() = 0;
    virtual int peek() = 0;
    virtual size_t write(uint8_t value) = 0;
    virtual void flush() = 0;
    void print(const char *) {}
    void print(int, int = 10) {}
    void println() {}
};
extern Stream &Serial;
