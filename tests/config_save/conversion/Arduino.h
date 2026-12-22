#pragma once
// The task mocks of the save adapter with what config.cpp needs.
#include "../adapter/Arduino.h"
#include <freertos/semphr.h>
#include <algorithm>
#define log_d(...) ((void)0)
#define log_w(...) ((void)0)
#define log_e(...) ((void)0)
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
#define strlcpy test_strlcpy
inline size_t strlcpy(char *out, const char *src, size_t size)
{
    return snprintf(out, size, "%s", src);
}
