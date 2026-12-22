#pragma once

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>

void configTime(long offset, int dst, const char *server1,
                const char *server2 = nullptr, const char *server3 = nullptr);

unsigned long millis(); // a test that needs it defines it
