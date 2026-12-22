#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

class String : public std::string {
public:
    using std::string::string;
    String(std::string value) : std::string(std::move(value)) {}
};

// Counts the critical sections, and none may be left open or nested.
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
inline int openSections = 0;
inline void portENTER_CRITICAL(portMUX_TYPE *) { if (openSections++) __builtin_trap(); }
inline void portEXIT_CRITICAL(portMUX_TYPE *) { if (--openSections) __builtin_trap(); }

void *ps_calloc(size_t count, size_t size);
