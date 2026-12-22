#pragma once

#include <cstddef>
#include <cstdint>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <string>

using std::abs; // As the Arduino core does.
#define PI 3.14159265358979323846
inline bool isDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)); }

class String : public std::string
{
public:
    using std::string::string;
    String(const std::string &text) : std::string(text) {}
    explicit String(char value) : std::string(1, value) {}
    explicit String(int value) : std::string(std::to_string(value)) {}
};

uint32_t millis();
#define log_d(...) ((void)0)
#define log_v(...) ((void)0)
#define log_w(...) ((void)0)
