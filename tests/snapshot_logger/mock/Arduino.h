#pragma once

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <string>
#include <sys/time.h>
#include <ctime>

#define timezone struct timezone

// The File mock checks what the logger writes; errors are not expected.
#define log_e(...) assert(!"unexpected log_e")

bool getLocalTime(struct tm *out, unsigned wait);
