#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
uint32_t millis();
void logged(const char *line);
#define log_e(format, ...) logged(__VA_ARGS__)
inline void logged(unsigned, const char *) {} // of src/radio/setup.cpp
