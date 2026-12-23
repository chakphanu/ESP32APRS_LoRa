#pragma once

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <string>
#include "Stream.h"
#include "esp_arduino_version.h"
#include <cassert>

extern bool settingsHeld;
extern void (*onLineEnd)();
extern void (*onReadByte)();
extern void (*onWriteBytes)();

class MockSerial : public Stream
{
public:
    std::string input;
    std::string output;
    std::string consumed;
    unsigned writes = 0;
    size_t writeLimit = SIZE_MAX; // Bytes that one write() takes.

    int available() override { return input.size(); }
    int peek() override { return input.empty() ? -1 : static_cast<unsigned char>(input.front()); }
    int read() override
    {
        assert(!settingsHeld);
        const int byte = peek();
        if (byte >= 0)
        {
            input.erase(0, 1);
            consumed += static_cast<char>(byte);
            if (onReadByte)
            {
                const auto hook = onReadByte;
                onReadByte = nullptr;
                hook();
            }
        }
        if (byte == '\n' && onLineEnd)
        {
            const auto hook = onLineEnd;
            onLineEnd = nullptr;
            hook();
        }
        return byte;
    }
    size_t write(uint8_t byte) override
    {
        assert(!settingsHeld);
        ++writes;
        output += static_cast<char>(byte);
        return 1;
    }
    size_t write(const uint8_t *data, size_t size) override
    {
        assert(!settingsHeld);
        ++writes;
        size = std::min(size, writeLimit);
        output.append(reinterpret_cast<const char *>(data), size);
        if (onWriteBytes)
        {
            const auto hook = onWriteBytes;
            onWriteBytes = nullptr;
            hook();
        }
        return size;
    }
    void begin(unsigned long, int = 0, int = 0, int = 0) {}
};

extern MockSerial Serial0, Serial1;
#if ARDUINO_USB_CDC_ON_BOOT
extern MockSerial Serial;
#else
#define Serial Serial0
#endif
#if SOC_UART_HP_NUM > 2 || (SOC_UART_NUM > 2 && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 6))
extern MockSerial Serial2;
#endif

unsigned long millis();
unsigned long micros();
void vTaskDelay(unsigned long ticks);
void mockLog(const char *format, ...);

#define log_d(...) mockLog(__VA_ARGS__)
#define portTICK_PERIOD_MS 1
#define INPUT_PULLUP 1
#define OUTPUT 2
#define SERIAL_8N1 0
inline void pinMode(int, int) {}
