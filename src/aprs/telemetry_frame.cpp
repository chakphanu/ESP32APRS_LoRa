#include "telemetry_frame.h"
#include "aprs/line.h"

#include <cmath>

namespace fw::aprs {

size_t formatTelemetryHeader(const TelemetryAddress &address, bool metadata, char *out, size_t cap)
{
    LineWriter line(out, cap);
    const Route route{address.source, address.ssid, address.pathIndex, address.path};
    appendHeader(line, route, "APE32L");
    if (metadata)
    {
        // An object or item reports under its own name.
        constexpr size_t width = 9;
        line.append(':');
        const size_t start = line.length();
        if (address.name.size() > 3)
            line.append(address.name);
        else
            appendStation(line, route);
        const size_t length = line.length() - start;
        if (length > width)
            line.fail();
        else
            line.format("%*s:", int(width - length), "");
    }
    return line.length();
}

namespace {

class TelemetryWriter
{
public:
    TelemetryWriter(const TelemetryAddress &address, bool metadata, char *out, size_t cap)
        : line_(out, cap)
    {
        const size_t length = formatTelemetryHeader(address, metadata, out, cap);
        if (length)
            line_.advance(length);
        else
            line_.fail();
    }

    void append(std::string_view text) { line_.append(text); }

    void appendCoefficient(float value)
    {
        if (!std::isfinite(value))
        {
            line_.fail();
            return;
        }
        const float magnitude = std::fabs(value);
        if (magnitude > 9999)
        {
            // Outside the Web range, retain the legacy formatting of large values.
            const char *format = std::trunc(value) == value ? "%.0f" : "%.3f";
            line_.format(format, double(value));
            return;
        }

        const int integer = static_cast<int>(value);
        if (static_cast<float>(integer) == value)
        {
            if (integer == 0 && std::signbit(value))
                append("-0");
            else
                line_.format("%d", integer);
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
                    line_.fail();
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
        line_.format("%s%u.%0*u", std::signbit(value) ? "-" : "", decimal / scale,
                     decimals, decimal % scale);
    }

    void appendSample(unsigned sequence, const uint8_t (&values)[5])
    {
        if (sequence > 999)
        {
            line_.fail();
            return;
        }
        line_.format("T#%03u,%03u,%03u,%03u,%03u,%03u,", sequence, unsigned(values[0]), unsigned(values[1]),
                     unsigned(values[2]), unsigned(values[3]), unsigned(values[4]));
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

    size_t length() const { return line_.length(); }

private:
    LineWriter line_;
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
