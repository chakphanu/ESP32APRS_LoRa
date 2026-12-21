#pragma once

#include <cstddef>
#include <cstdint>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>

#define PI 3.14159265358979323846
inline bool isDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)); }

void checkTelemetryLocksReleased();

class String : public std::string
{
public:
    using std::string::string;
    String(const std::string &text) : std::string(text) {}
    explicit String(int value) : std::string(std::to_string(value)) {}
    inline static bool failConcat = false;
    bool concat(const char *text, unsigned int length)
    {
        checkTelemetryLocksReleased();
        if (!text || failConcat)
            return false;
        append(text, length);
        return true;
    }
};

uint32_t millis();
struct MockESP
{
    unsigned getFreeHeap() const { return 0; }
};
inline MockESP ESP;
void warn(const char *fmt, ...);
#define log_w(...) warn(__VA_ARGS__)
#define log_d(...) ((void)0)
#define log_v(...) ((void)0)
