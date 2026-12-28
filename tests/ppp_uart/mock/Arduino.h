#pragma once

#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Stream.h"

extern bool settingsHeld;

class MockSerial : public Stream
{
public:
    unsigned writes = 0;
    size_t write(uint8_t) override
    {
        assert(!settingsHeld);
        ++writes;
        return 1;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
};

extern MockSerial Serial;

unsigned long millis();
void delay(unsigned long ms);
void pinMode(int pin, int mode);
void digitalWrite(int pin, bool level);
void mockLog(const char *format, ...);
#define log_d(...) mockLog(__VA_ARGS__)
#define log_i(...) mockLog(__VA_ARGS__)
#define INPUT 0x01
#define OUTPUT 0x03
#define OUTPUT_OPEN_DRAIN 0x13
