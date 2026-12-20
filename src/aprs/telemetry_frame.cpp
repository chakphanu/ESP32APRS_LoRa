#include "telemetry_frame.h"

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

} // namespace fw::aprs
