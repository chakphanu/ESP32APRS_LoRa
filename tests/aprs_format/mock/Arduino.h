#pragma once

// Arduino String from the installed core, without the rest of the framework.
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "WString.h"

#define PI 3.14159265358979323846
#define RTC_DATA_ATTR
inline bool isDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)); }
uint32_t millis();
#define log_d(...) ((void)0)
#define log_v(...) ((void)0)
#define log_w(...) ((void)0)
#define log_e(...) ((void)0)
