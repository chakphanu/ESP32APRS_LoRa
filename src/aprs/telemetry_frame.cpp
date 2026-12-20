#include "telemetry_frame.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace fw::aprs {

static char *append(char *out, std::string_view text)
{
    if (!text.empty())
        memcpy(out, text.data(), text.size());
    return out + text.size();
}

size_t formatTelemetryHeader(const TelemetryAddress &address, bool metadata, char *out, size_t cap)
{
    if (!out || !cap)
        return 0;
    out[0] = '\0';

    char ssid[5] = "";
    size_t ssidLength = 0;
    if (address.ssid)
    {
        const int length = snprintf(ssid, sizeof(ssid), "-%u", unsigned(address.ssid));
        if (length < 0 || static_cast<size_t>(length) >= sizeof(ssid))
            return 0;
        ssidLength = length;
    }
    const size_t stationLength = address.source.size() + ssidLength;
    const bool named = address.name.size() > 3;
    const size_t addresseeLength = named ? address.name.size() : stationLength;
    constexpr size_t addresseeWidth = 9;
    if (metadata && addresseeLength > addresseeWidth)
        return 0;

    // Destination SSID encodes the trace setting for path indices 1 through 4.
    std::string_view pathMarker;
    std::string_view path;
    char trace = '0';
    if (address.pathIndex >= 5)
    {
        pathMarker = ",";
        path = address.path;
    }
    else if (address.pathIndex)
    {
        pathMarker = "-";
        trace += address.pathIndex;
        path = std::string_view(&trace, 1);
    }

    constexpr std::string_view destination = ">APE32L";
    const size_t length = stationLength + destination.size() + pathMarker.size() +
                          path.size() + 1 + (metadata ? addresseeWidth + 2 : 0);
    if (length >= cap)
        return 0;

    char *cursor = append(out, address.source);
    cursor = append(cursor, std::string_view(ssid, ssidLength));
    cursor = append(cursor, destination);
    cursor = append(cursor, pathMarker);
    cursor = append(cursor, path);
    *cursor++ = ':';
    if (metadata)
    {
        *cursor++ = ':';
        const auto addressee = named ? address.name : std::string_view(out, stationLength);
        cursor = append(cursor, addressee);
        const size_t padding = addresseeWidth - addresseeLength;
        memset(cursor, ' ', padding);
        cursor += padding;
        *cursor++ = ':';
    }
    *cursor = '\0';
    return length;
}

size_t formatTelemetryFrame(const TelemetryAddress &address, bool metadata, std::string_view body,
                            char *out, size_t cap)
{
    const size_t headerLength = formatTelemetryHeader(address, metadata, out, cap);
    if (!headerLength)
        return 0;

    const size_t remaining = cap - headerLength;
    const size_t suffixLength = metadata ? 1 : 0;
    if (body.size() >= remaining || suffixLength >= remaining - body.size())
    {
        out[0] = '\0';
        return 0;
    }

    char *cursor = append(out + headerLength, body);
    if (metadata)
        *cursor++ = ' ';
    *cursor = '\0';
    return cursor - out;
}

namespace {

class TelemetryWriter
{
public:
    TelemetryWriter(const TelemetryAddress &address, bool metadata, char *out, size_t cap)
        : out_(out), cap_(cap), length_(formatTelemetryHeader(address, metadata, out, cap))
    {
    }

    void append(std::string_view text)
    {
        if (!length_)
            return;
        if (text.size() >= cap_ - length_)
        {
            fail();
            return;
        }
        fw::aprs::append(out_ + length_, text);
        length_ += text.size();
        out_[length_] = '\0';
    }

    void appendCoefficient(float value)
    {
        if (!length_)
            return;
        if (!std::isfinite(value))
        {
            fail();
            return;
        }
        const char *format = std::trunc(value) == value ? "%.0f" : "%.3f";
        advance(snprintf(out_ + length_, cap_ - length_, format, double(value)));
    }

    void appendSample(unsigned sequence, const uint8_t (&values)[5])
    {
        if (!length_)
            return;
        if (sequence > 999)
        {
            fail();
            return;
        }
        advance(snprintf(out_ + length_, cap_ - length_, "T#%03u,%03u,%03u,%03u,%03u,%03u,",
                         sequence, unsigned(values[0]), unsigned(values[1]), unsigned(values[2]),
                         unsigned(values[3]), unsigned(values[4])));
    }

    void appendBits(uint8_t bits)
    {
        char text[8];
        for (char &bit : text)
        {
            bit = (bits & 1) ? '1' : '0';
            bits >>= 1;
        }
        append(std::string_view(text, sizeof(text)));
    }

    size_t length() const { return length_; }

private:
    void advance(int written)
    {
        if (written < 0 || static_cast<size_t>(written) >= cap_ - length_)
            fail();
        else
            length_ += written;
    }

    void fail()
    {
        length_ = 0;
        out_[0] = '\0';
    }

    char *out_;
    size_t cap_;
    size_t length_;
};

} // namespace

size_t formatTelemetryLabels(const TelemetryAddress &address, bool units,
                             const std::string_view (&fields)[13], char *out, size_t cap)
{
    TelemetryWriter writer(address, true, out, cap);
    writer.append(units ? "UNIT." : "PARM.");
    for (size_t i = 0; i < 13; ++i)
    {
        if (i)
            writer.append(",");
        writer.append(fields[i]);
    }
    writer.append(" ");
    return writer.length();
}

size_t formatTelemetryEqns(const TelemetryAddress &address, const float (&coefficients)[5][3],
                           char *out, size_t cap)
{
    TelemetryWriter writer(address, true, out, cap);
    writer.append("EQNS.");
    for (size_t i = 0; i < 5; ++i)
    {
        for (size_t j = 0; j < 3; ++j)
        {
            if (i || j)
                writer.append(",");
            writer.appendCoefficient(coefficients[i][j]);
        }
    }
    writer.append(" ");
    return writer.length();
}

size_t formatTelemetryBits(const TelemetryAddress &address, uint8_t active, std::string_view comment,
                           char *out, size_t cap)
{
    TelemetryWriter writer(address, true, out, cap);
    writer.append("BITS.");
    writer.appendBits(active);
    writer.append(",");
    writer.append(comment);
    writer.append(" ");
    return writer.length();
}

size_t formatTelemetryData(const TelemetryAddress &address, unsigned sequence,
                           const uint8_t (&values)[5], uint8_t bits, uint8_t active,
                           char *out, size_t cap)
{
    TelemetryWriter writer(address, false, out, cap);
    writer.appendSample(sequence, values);
    writer.appendBits(static_cast<uint8_t>(~(bits ^ active)));
    return writer.length();
}

} // namespace fw::aprs
