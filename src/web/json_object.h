#pragma once

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace fw::web {

// Writes one flat JSON object into a buffer of the caller. An object that does
// not fit has length 0, so no answer is ever sent cut.
class JsonObject
{
public:
    template <size_t N>
    explicit JsonObject(char (&out)[N]) : JsonObject(out, N) {}
    JsonObject(char *out, size_t capacity) : out_(out), capacity_(capacity) { print("{"); }

    // Null without a value.
    void text(const char *key, const char *value)
    {
        if (value)
            return text(key, value, std::strlen(value));
        name(key);
        print("null");
    }
    void text(const char *key, const char *value, size_t length)
    {
        name(key);
        quote(value, length);
    }
    void flag(const char *key, bool value)
    {
        name(key);
        print(value ? "true" : "false");
    }
    void number(const char *key, long long value)
    {
        name(key);
        print("%lld", value);
    }
    // A value that is not known now is null, never a zero.
    void real(const char *key, bool known, double value, int decimals)
    {
        name(key);
        if (known && std::isfinite(value))
            print("%.*f", decimals, value);
        else
            print("null");
    }

    // The same with every digit that a float or a longer number may need.
    void real(const char *key, bool known, double value)
    {
        name(key);
        if (known && std::isfinite(value))
            print("%.9g", value);
        else
            print("null");
    }

    // As a person writes it: 10.4 and not 10.39999962.
    void real(const char *key, float value)
    {
        name(key);
        shortest(value);
    }
    void beginList(const char *key)
    {
        name(key);
        print("[");
        first_ = true;
    }
    // One [value] or [value, "label"] of a list.
    void item(float value, const char *label)
    {
        print(first_ ? "[" : ",[");
        first_ = false;
        shortest(value);
        if (label)
        {
            print(",");
            quote(label, std::strlen(label));
        }
        print("]");
    }
    void item(float x, float y)
    {
        print(first_ ? "[" : ",[");
        first_ = false;
        shortest(x);
        print(",");
        shortest(y);
        print("]");
    }
    void item(int value)
    {
        print(first_ ? "" : ",");
        first_ = false;
        print("%d", value);
    }
    void item(const char *text)
    {
        print(first_ ? "" : ",");
        first_ = false;
        quote(text, std::strlen(text));
    }
    // An object of a list. The calls up to endItem() write into it.
    void beginItem()
    {
        print(first_ ? "{" : ",{");
        first_ = true;
    }
    void endItem()
    {
        print("}");
        first_ = false;
    }
    void endList()
    {
        print("]");
        first_ = false;
    }

    // Close the object. Returns its length, or 0 when it did not fit.
    size_t finish()
    {
        print("}");
        return fits_ ? used_ : 0;
    }

private:
    void quote(const char *value, size_t length)
    {
        print("\"");
        for (; length; --length, ++value)
        {
            const unsigned char c = *value;
            if (c == '"' || c == '\\')
                print("\\%c", c);
            else
                print(c < 32 ? "\\u%04x" : "%c", c);
        }
        print("\"");
    }
    void shortest(float value)
    {
        if (!std::isfinite(value))
            return print("null");
        // The shortest number within one step of the float: ArduinoJson reads
        // 161.975 as the float next to it. Nine digits are enough for each.
        char text[20];
        for (int digits = 6; digits <= 9; ++digits)
        {
            std::snprintf(text, sizeof(text), "%.*g", digits, double(value));
            const float back = std::strtof(text, nullptr);
            if (back >= std::nextafter(value, -INFINITY) && back <= std::nextafter(value, INFINITY))
                break;
        }
        print("%s", text);
    }
    void name(const char *key)
    {
        print(first_ ? "\"%s\":" : ",\"%s\":", key);
        first_ = false;
    }
    __attribute__((format(printf, 2, 3))) void print(const char *format, ...)
    {
        if (!fits_)
            return;
        va_list values;
        va_start(values, format);
        const int length = std::vsnprintf(out_ + used_, capacity_ - used_, format, values);
        va_end(values);
        fits_ = length >= 0 && size_t(length) < capacity_ - used_;
        if (fits_)
            used_ += length;
    }

    char *out_;
    size_t capacity_;
    size_t used_ = 0;
    bool first_ = true;
    bool fits_ = true;
};

} // namespace fw::web
