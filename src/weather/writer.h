#pragma once

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace fw::wx {

class Writer
{
public:
    Writer(char *out, size_t capacity) : out_(out), capacity_(out ? capacity : 0)
    {
        if (capacity_)
            out_[0] = '\0';
    }

    void append(const char *text)
    {
        if (!capacity_)
            return;

        const size_t count = std::strlen(text);
        if (count >= capacity_ - length_)
        {
            fail();
            return;
        }
        std::memcpy(out_ + length_, text, count + 1);
        length_ += count;
    }

    void appendFormat(const char *format, ...)
    {
        if (!capacity_)
            return;

        const size_t remaining = capacity_ - length_;
        va_list args;
        va_start(args, format);
        const int count = std::vsnprintf(out_ + length_, remaining, format, args);
        va_end(args);
        if (count < 0 || static_cast<size_t>(count) >= remaining)
        {
            fail();
            return;
        }
        length_ += static_cast<size_t>(count);
    }

    size_t size() const { return length_; }

private:
    void fail()
    {
        out_[0] = '\0';
        capacity_ = 0;
        length_ = 0;
    }

    char *out_;
    size_t capacity_;
    size_t length_ = 0;
};

} // namespace fw::wx
