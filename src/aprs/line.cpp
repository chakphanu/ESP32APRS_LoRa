#include "aprs/line.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace fw::aprs {

LineWriter::LineWriter(char *out, size_t capacity) : out_(out), capacity_(capacity), ok_(out && capacity)
{
    if (ok_)
        out_[0] = '\0';
}

void LineWriter::fail()
{
    if (ok_)
        out_[0] = '\0';
    length_ = 0;
    ok_ = false;
}

LineWriter &LineWriter::append(std::string_view text)
{
    if (!ok_)
        return *this;
    if (text.size() >= capacity_ - length_)
    {
        fail();
        return *this;
    }
    if (!text.empty())
        memcpy(out_ + length_, text.data(), text.size());
    length_ += text.size();
    out_[length_] = '\0';
    return *this;
}

LineWriter &LineWriter::format(const char *format, ...)
{
    if (!ok_)
        return *this;
    va_list args;
    va_start(args, format);
    const int written = vsnprintf(out_ + length_, capacity_ - length_, format, args);
    va_end(args);
    if (written < 0 || size_t(written) >= capacity_ - length_)
        fail();
    else
        length_ += strlen(out_ + length_);
    return *this;
}

void LineWriter::advance(size_t written)
{
    if (!ok_)
        return;
    if (written >= capacity_ - length_)
        fail();
    else
        length_ += written;
}

void appendStation(LineWriter &line, const Route &route)
{
    line.append(route.call);
    if (route.ssid)
        line.format("-%u", unsigned(route.ssid));
}

void appendHeader(LineWriter &line, const Route &route, std::string_view destination)
{
    appendStation(line, route);
    line.append('>').append(destination);
    if (route.pathIndex >= 5)
    {
        if (!route.path.empty())
            line.append(',').append(route.path);
    }
    else if (route.pathIndex)
        line.append('-').append(char('0' + route.pathIndex));
    line.append(':');
}

} // namespace fw::aprs
