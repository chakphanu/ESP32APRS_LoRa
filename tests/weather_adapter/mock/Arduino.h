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

void *ps_calloc(size_t count, size_t size);
inline unsigned long millis() { return 100000; }
