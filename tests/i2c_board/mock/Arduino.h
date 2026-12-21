#pragma once
#include <cstdint>
#include <ctime>

constexpr int INPUT = 0;
constexpr int OUTPUT = 1;
constexpr int INPUT_PULLUP = 2;
constexpr int INPUT_OPEN_DRAIN = 3;
constexpr int ANALOG = 4;
constexpr int OUTPUT_OPEN_DRAIN = 5;
constexpr int LOW = 0;
constexpr int HIGH = 1;
constexpr int ADC_11db = 3;

uint32_t millis();
void pinMode(int pin, int mode);
void digitalWrite(int pin, int value);
void analogReadResolution(int value);
void analogSetAttenuation(int value);
void setCpuFrequencyMhz(int value);
bool getLocalTime(struct tm *, uint32_t);
void testLog(const char *, ...);
#define log_d(...) testLog(__VA_ARGS__)
#define log_e(...) testLog(__VA_ARGS__)
