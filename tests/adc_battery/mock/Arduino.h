#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

constexpr int ADC_11db = 11, HIGH = 1;
void analogReadResolution(int bits);
void analogSetAttenuation(int attenuation);
uint32_t analogReadMilliVolts(int pin);
void digitalWrite(int pin, int level);
#define log_e(...) ((void)0)
