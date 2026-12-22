#pragma once

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>

namespace fw::web {

// Writes one flat JSON object into a buffer of the caller. An object that does
// not fit has length 0, so no answer is ever sent cut.
class JsonObject
{
public:
    template <size_t N>
    explicit JsonObject(char (&out)[N]) : out_(out), capacity_(N) { print("{"); }

    void text(const char *key, const char *value)
    {
        name(key);
        print("\"");
        for (; *value; ++value)
        {
            const unsigned char c = *value;
            if (c == '"' || c == '\\')
                print("\\%c", c);
            else
                print(c < 32 ? "\\u%04x" : "%c", c);
        }
        print("\"");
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

    // Close the object. Returns its length, or 0 when it did not fit.
    size_t finish()
    {
        print("}");
        return fits_ ? used_ : 0;
    }

private:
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
