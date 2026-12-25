#pragma once
#include <cstdint>
#include <string>
uint32_t millis();
#define log_d(...) ((void)0)
#define log_e(...) ((void)0)
void logLine(char level, const char *format, ...);
#define log_i(...) logLine('I', __VA_ARGS__)
#define log_w(...) logLine('W', __VA_ARGS__)
