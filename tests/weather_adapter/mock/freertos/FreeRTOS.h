#pragma once

// Counts the critical sections, and none may be left open or nested.
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
inline int openSections = 0;
inline void portENTER_CRITICAL(portMUX_TYPE *) { if (openSections++) __builtin_trap(); }
inline void portEXIT_CRITICAL(portMUX_TYPE *) { if (--openSections) __builtin_trap(); }
