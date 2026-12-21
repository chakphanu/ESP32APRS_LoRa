#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

class String : public std::string {
public:
    using std::string::string;
    String(const std::string &value) : std::string(value) {}
    String(double value, int decimals) {
        char text[64];
        std::snprintf(text, sizeof(text), "%.*f", decimals, value);
        assign(text);
    }
    String substring(unsigned start, unsigned end) const {
        return String(substr(start, end - start));
    }
};
