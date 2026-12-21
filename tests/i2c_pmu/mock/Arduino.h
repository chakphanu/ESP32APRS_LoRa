#pragma once
#include <cstdint>
#include <cstddef>
#include <cstdio>
constexpr int LOW = 0, HIGH = 1;
constexpr int OUTPUT = 2, OUTPUT_OPEN_DRAIN = 3, INPUT_PULLUP = 4, INPUT = 5;
void delay(unsigned long ms);
uint32_t millis();
void pinMode(int pin, int mode);
void digitalWrite(int pin, int level);
void ledcWrite(int pin, uint32_t duty);
void boardLog();
template<class... Args> void boardLog(const char *, Args...) { boardLog(); }
#define log_d(...) boardLog(__VA_ARGS__)
#define log_e(...) boardLog(__VA_ARGS__)
