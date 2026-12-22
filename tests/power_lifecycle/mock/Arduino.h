#pragma once
#include <cstdint>
#include <cstddef>
#include <freertos/FreeRTOS.h>
extern uint32_t now;
inline void (*onMillis)() = nullptr;
inline uint32_t millis()
{
    if (onMillis)
    {
        const auto hook = onMillis;
        onMillis = nullptr;
        hook();
    }
    return now;
}
void delay(unsigned long ms);
void setCpuFrequencyMhz(unsigned frequency);
#ifdef POWER_TEST_LOG
void boardLog();
#define log_d(...) boardLog()
#define log_e(...) boardLog()
#else
#define log_d(...) ((void)0)
void countError();
#define log_e(...) countError()
#endif
constexpr int LOW = 0, HIGH = 1;
constexpr int OUTPUT = 2, OUTPUT_OPEN_DRAIN = 3, INPUT_PULLUP = 4, ESP_RST_DEEPSLEEP = 5;
void pinMode(int pin, int mode);
void digitalWrite(int pin, int level);
int digitalRead(int pin);
void ledcWrite(int pin, uint32_t duty);

class String
{
public:
    String(const char *) {}
};
