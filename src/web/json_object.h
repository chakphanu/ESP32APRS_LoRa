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
    // A number of a list with this many decimals, null without a value.
    void itemReal(bool known, double value, int decimals)
    {
        print(first_ ? "" : ",");
        first_ = false;
        if (known && std::isfinite(value))
            print("%.*f", decimals, value);
        else
            print("null");
    }
    void item(const char *text)
    {
        print(first_ ? "" : ",");
        first_ = false;
        quote(text, std::strlen(text));
    }
    // An object under a name. The calls up to endItem() write into it.
    void beginObject(const char *key)
    {
        name(key);
        print("{");
        first_ = true;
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
    // A list inside a list. The calls up to endRow() write into it.
    void beginRow()
    {
        print(first_ ? "[" : ",[");
        first_ = true;
    }
    void endRow() { endList(); }
    void item(long long value)
    {
        print(first_ ? "" : ",");
        first_ = false;
        print("%lld", value);
    }
    // A text that may hold any byte. What is no UTF-8 becomes U+FFFD.
    void itemUtf8(const char *value, size_t length)
    {
        print(first_ ? "\"" : ",\"");
        first_ = false;
        while (length)
        {
            size_t size = sequence(reinterpret_cast<const unsigned char *>(value), length);
            if (!size)
                print("\\ufffd");
            else if (size == 1)
                escape(*value);
            else
                print("%.*s", int(size), value);
            size = size ? size : 1;
            value += size;
            length -= size;
        }
        print("\"");
    }

    // For a list that takes as many items as fit: back() takes away what came after the
    // mark, also an item that did not fit.
    struct Mark
    {
        size_t used;
        bool first;
    };
    Mark mark() const { return {used_, first_}; }
    size_t length() const { return used_; }
    bool fits() const { return fits_; }
    void back(const Mark &mark)
    {
        used_ = mark.used;
        first_ = mark.first;
        out_[used_] = '\0';
        fits_ = true;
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
            escape(*value);
        print("\"");
    }
    void escape(unsigned char c)
    {
        if (c == '"' || c == '\\')
            print("\\%c", c);
        else
            print(c < 32 ? "\\u%04x" : "%c", c);
    }
    // The length of the UTF-8 sequence at `at`, 0 if there is none.
    static size_t sequence(const unsigned char *at, size_t left)
    {
        const unsigned char c = at[0];
        if (c < 0x80)
            return 1;
        const size_t size = c < 0xc2 ? 0 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : c < 0xf5 ? 4 : 0;
        if (!size || size > left)
            return 0;
        // The second byte keeps out what is too long, a surrogate and what is above U+10FFFF.
        const unsigned char low = c == 0xe0 ? 0xa0 : c == 0xf0 ? 0x90 : 0x80;
        const unsigned char high = c == 0xed ? 0x9f : c == 0xf4 ? 0x8f : 0xbf;
        if (at[1] < low || at[1] > high)
            return 0;
        for (size_t i = 2; i < size; ++i)
            if ((at[i] & 0xc0) != 0x80)
                return 0;
        return size;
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
