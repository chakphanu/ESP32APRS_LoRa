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

// Tests that expect errors count them.
inline unsigned logErrors = 0;
#define log_e(...) (++logErrors)

unsigned long millis();
bool getLocalTime(struct tm *out, unsigned wait);
