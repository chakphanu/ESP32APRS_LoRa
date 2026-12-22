// The part of the ESP32 core that text output needs. Numbers are rounded by the
// algorithm of the core, because printf() rounds ties in another way.
#pragma once
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#define PROGMEM
#define PSTR(text) text
#define F(text) reinterpret_cast<const __FlashStringHelper *>(text)
#define log_d(...) ((void)0)
#define log_v(...) ((void)0)
#define isDigit(c) isdigit(c)
#define PI 3.14159265358979323846
class __FlashStringHelper;
using std::abs;

inline std::string coreDecimal(double value, unsigned digits)
{
    if (std::isnan(value) || std::isinf(value))
        return std::isnan(value) ? "nan" : "inf";
    if (std::fabs(value) > 4294967040.0)
        return "ovf";
    std::string text = value < 0 ? "-" : "";
    double rounding = 0.5;
    for (unsigned i = 0; i < digits; ++i)
        rounding /= 10.0;
    value = std::fabs(value) + rounding;
    double rest = value - uint32_t(value);
    text += std::to_string(uint32_t(value));
    if (digits)
        text += '.';
    while (digits--)
    {
        rest *= 10.0;
        text += char('0' + int(rest));
        rest -= int(rest);
    }
    return text;
}

class String
{
public:
    String(const char *text = "") : text(text ? text : "") {}
    String(const std::string &text) : text(text) {}
    String(double value, unsigned digits) : text(coreDecimal(value, digits)) {}
    const char *c_str() const { return text.c_str(); }
    unsigned length() const { return text.size(); }
    int indexOf(const char *what, int from) const
    {
        const auto at = text.find(what, from < 0 ? 0 : from);
        return at == std::string::npos ? -1 : int(at);
    }
    String substring(unsigned from) const { return from < text.size() ? text.substr(from) : ""; }
    String substring(unsigned from, unsigned to) const { return text.substr(from, to - from); }
    friend String operator+(const String &a, const String &b) { return a.text + b.text; }

private:
    std::string text;
};

class Print
{
public:
    virtual ~Print() = default;
    virtual size_t write(uint8_t c) = 0;
    size_t write(const uint8_t *text, size_t length)
    {
        for (size_t i = 0; i < length; ++i)
            write(text[i]);
        return length;
    }
    size_t print(const char *text)
    {
        size_t n = 0;
        while (text && text[n])
            write(uint8_t(text[n++]));
        return n;
    }
    size_t print(const String &text) { return print(text.c_str()); }
    size_t print(char c) { return write(uint8_t(c)); }
    size_t print(int value) { return print(std::to_string(value).c_str()); }
    size_t print(unsigned value) { return print(std::to_string(value).c_str()); }
    size_t print(double value, int digits = 2) { return print(coreDecimal(value, digits).c_str()); }
    size_t println(const char *text) { return print(text) + print("\r\n"); }
    size_t printf(const char *format, ...) __attribute__((format(printf, 2, 3)))
    {
        char text[512];
        va_list values;
        va_start(values, format);
        vsnprintf(text, sizeof(text), format, values);
        va_end(values);
        return print(text);
    }
};

unsigned long millis();
inline void delay(unsigned) {}
