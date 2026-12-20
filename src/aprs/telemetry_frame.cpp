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
        const float magnitude = std::fabs(value);
        if (magnitude > 9999)
        {
            // Outside the Web range, retain the legacy formatting of large values.
            const char *format = std::trunc(value) == value ? "%.0f" : "%.3f";
            advance(snprintf(out_ + length_, cap_ - length_, format, double(value)));
            return;
        }

        const int integer = static_cast<int>(value);
        if (static_cast<float>(integer) == value)
        {
            if (integer == 0 && std::signbit(value))
                append("-0");
            else
                advance(snprintf(out_ + length_, cap_ - length_, "%d", integer));
            return;
        }

        // Scale once to the finest Web decimal grid. Truncation keeps enough
        // digits to round directly to three or four places without double rounding.
        const double scaled = double(magnitude) * 100000;
        const unsigned truncated = static_cast<unsigned>(scaled);
        unsigned decimal = (truncated + 50) / 100;
        unsigned scale = 1000;
        int decimals = 3;
        if (static_cast<float>(decimal) / 1000.0f != magnitude)
        {
            decimal = (truncated + 5) / 10;
            scale = 10000;
            decimals = 4;
            if (static_cast<float>(double(decimal) / 10000) != magnitude)
            {
                decimal = static_cast<unsigned>(scaled + 0.5);
                if (!decimal)
                {
                    fail();
                    return;
                }
                scale = 100000;
                decimals = 5;
                // A reload can shift the value slightly off the decimal grid.
                // Trim the rounded result even if it cannot recover that float.
                while (decimals > 3 && decimal % 10 == 0)
                {
                    decimal /= 10;
                    scale /= 10;
                    --decimals;
                }
            }
        }
        advance(snprintf(out_ + length_, cap_ - length_, "%s%u.%0*u",
                         std::signbit(value) ? "-" : "", decimal / scale,
                         decimals, decimal % scale));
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
                           char *out, size_t cap, const PositionTelemetryChannels *channels)
{
    if (channels)
    {
        if (out && cap)
            out[0] = '\0';
        if (channels->count > telemetryBase91Channels)
            return 0;
        for (size_t i = 0; i < channels->count; ++i)
            if (channels->entries[i].slot >= telemetryBase91Channels)
                return 0;
    }

    TelemetryWriter writer(address, true, out, cap);
    writer.append("EQNS.");
    constexpr float identity[] = {0, 1, 0};
    for (size_t i = 0; i < 5; ++i)
    {
        const float *row = coefficients[i];
        if (channels)
            row = i < channels->count ? coefficients[channels->entries[i].slot] : identity;
        for (size_t j = 0; j < 3; ++j)
        {
            if (i || j)
                writer.append(",");
            writer.appendCoefficient(row[j]);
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
