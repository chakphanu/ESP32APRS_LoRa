#pragma once
#include <cstdint>
#include <cstdio>
#define log_e(...) (++errorLogs, void(std::snprintf(nullptr, 0, __VA_ARGS__)))
extern unsigned errorLogs;
uint32_t millis();
void delay(uint32_t ms);
[[noreturn]] void esp_restart();
