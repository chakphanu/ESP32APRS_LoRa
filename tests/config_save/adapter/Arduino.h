#pragma once

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>

// Declared by every core; the host has no PSRAM.
inline void *ps_calloc(size_t, size_t) { return nullptr; }

void configTime(long offset, int dst, const char *server1,
                const char *server2 = nullptr, const char *server3 = nullptr);

unsigned long millis(); // a test that needs it defines it
