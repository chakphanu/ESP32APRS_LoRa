#pragma once
#include <cassert>
#include <stdint.h>

namespace mock {
inline unsigned criticalDepth = 0;
inline unsigned criticalEntries = 0;
inline uint32_t now = 0;
void delay(unsigned long ms);

inline void outsideCritical()
{
    assert(criticalDepth == 0);
}
}

struct portMUX_TYPE {};
#define portMUX_INITIALIZER_UNLOCKED {}
inline void portENTER_CRITICAL(portMUX_TYPE *)
{
    assert(mock::criticalDepth == 0);
    ++mock::criticalDepth;
    ++mock::criticalEntries;
}

inline void portEXIT_CRITICAL(portMUX_TYPE *)
{
    assert(mock::criticalDepth == 1);
    --mock::criticalDepth;
}

inline unsigned long millis()
{
    mock::outsideCritical();
    return mock::now;
}

inline void delay(unsigned long ms) { mock::delay(ms); }
#define log_d(...) mock::outsideCritical()
