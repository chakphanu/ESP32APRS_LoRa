#pragma once

#include <cstdarg>
#include <cstdint>
#include <string>
#include "Stream.h"

class MockSerial : public Stream
{
public:
    std::string input;
    std::string output;

    int available() override { return input.size(); }
    int peek() override { return input.empty() ? -1 : static_cast<unsigned char>(input.front()); }
    int read() override
    {
        const int byte = peek();
        if (byte >= 0)
            input.erase(0, 1);
        return byte;
    }
    size_t write(uint8_t byte) override
    {
        output += static_cast<char>(byte);
        return 1;
    }
    void begin(unsigned long, int = 0, int = 0, int = 0) {}
};

extern MockSerial Serial0, Serial1, Serial;
#if SOC_UART_NUM > 2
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
