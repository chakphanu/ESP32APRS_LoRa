#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
uint32_t millis();
void logged(const char *line);
#define log_e(format, line) logged(line)
