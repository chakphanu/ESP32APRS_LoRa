#include "igate_uplink.h"
#include "aprs/line.h"
#include "aprs/uplink.h"
#include <strings.h>
#include <cstring>

// Check address tokens only. A payload may legitimately mention these words.
// https://www.aprs-is.net/IGateDetails.aspx
static bool internetMarker(const char *call, size_t len)
{
    return len == 5 && (!strncasecmp(call, "TCPIP", len) || !strncasecmp(call, "TCPXX", len));
}

static bool blockedHop(const char *call, size_t len, bool repeated)
{
    // Only the matching satellite hop can satisfy the repeat requirement.
    if (!repeated)
    {
        const std::string_view hop(call, len);
        static constexpr std::string_view satellites[] = {"RS0ISS", "YBOX", "YBSAT", "PSAT", "W3ADO", "BJ1SI"};
        for (const auto satellite : satellites)
            if (hop.compare(0, satellite.size(), satellite) == 0)
                return true;
    }
    return internetMarker(call, len) ||
           (len == 6 && (!strncasecmp(call, "RFONLY", len) || !strncasecmp(call, "NOGATE", len))) ||
           (len == 3 && !strncasecmp(call, "qA", 2)) ||
           (len == 1 && (call[0] == 'I' || call[0] == 'i'));
}

static bool gatePathAllowed(const AX25Msg &packet)
{
    if (internetMarker(packet.src.call, strlen(packet.src.call)) ||
        internetMarker(packet.dst.call, strlen(packet.dst.call)))
        return false;

    for (int i = 0; i < packet.rpt_count; ++i)
    {
        const char *call = packet.rpt_list[i].call;
        if (blockedHop(call, strlen(call), packet.rpt_flags & (1u << i)))
            return false;
    }
    return true;
}

// External TNCs and third-party packets carry TNC2 headers.
// Validate the header in place so the original spelling and path survive.
static bool validAddress(const char *begin, const char *end, bool source, bool hop)
{
    const bool repeated = hop && end > begin && end[-1] == '*';
    if (repeated)
        --end;
    if (begin == end || end - begin > 9)
        return false;
    const char *baseEnd = end;
    for (const char *p = begin; p < end; ++p)
    {
        const char c = *p;
        if (c == '-' && baseEnd == end)
        {
            baseEnd = p;
            if (end - p < 2 || end - p > 3 || (end - p == 2 && p[1] == '0'))
                return false;
        }
        else if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
            return false;
    }
    const size_t len = baseEnd - begin;
    if (len < (source ? 3u : 1u))
        return false;
    return hop ? !blockedHop(begin, len, repeated) : !internetMarker(begin, len);
}

static bool validHeader(const char *begin, const char *end)
{
    const char *sep = static_cast<const char *>(memchr(begin, '>', end - begin));
    if (!sep || !validAddress(begin, sep, true, false))
        return false;

    bool hop = false;
    do
    {
        begin = sep + 1;
        sep = static_cast<const char *>(memchr(begin, ',', end - begin));
        if (!validAddress(begin, sep ? sep : end, false, hop))
            return false;
        hop = true;
    } while (sep);
    return true;
}

static bool acceptInformation(const char *data, const char *end, fw::aprs::UplinkPacket &out)
{
    // Accept one trailing line ending. Never join payload fragments or change
    // whitespace. The network writer supplies the APRS-IS CRLF terminator.
    if (data == end)
        return false;
    if (end[-1] == '\n')
        --end;
    if (end > data && end[-1] == '\r')
        --end;
    if (memchr(data, '\r', end - data) || memchr(data, '\n', end - data) ||
        memchr(data, '\0', end - data))
        return false;

    // Check each wrapper before removing it. Never gate generic queries.
    // https://www.aprs-is.net/IGating.aspx
    const char *inner = nullptr;
    while (data < end && *data == '}')
    {
        inner = data + 1;
        const char *colon = static_cast<const char *>(memchr(inner, ':', end - inner));
        if (!colon || !validHeader(inner, colon))
            return false;
        data = colon + 1;
    }
    if (data == end || *data == '?')
        return false;

    out.origin = inner ? std::string_view(inner, data - inner - 1) : std::string_view();
    out.payload = std::string_view(data, end - data);
    return true;
}

bool fw::aprs::acceptUplink(const AX25Msg &packet, UplinkPacket &out)
{
    if (packet.ctrl != AX25_CTRL_UI || packet.pid != AX25_PID_NOLAYER3 ||
        packet.len == 0 || packet.len > sizeof(packet.info) ||
        packet.rpt_count > AX25_MAX_RPT || !gatePathAllowed(packet))
        return false;
    const char *data = reinterpret_cast<const char *>(packet.info);
    return acceptInformation(data, data + packet.len, out);
}

bool fw::aprs::acceptTncUplink(const Tnc2Payload &packet)
{
    UplinkPacket checked;
    return packet.info && validHeader(packet.source, packet.info - 1) &&
           acceptInformation(packet.info, packet.end, checked);
}

static void appendAddress(fw::aprs::LineWriter &line, const AX25Call &address)
{
    line.append(address.call);
    if (address.ssid)
        line.format("-%u", unsigned(address.ssid));
}

size_t fw::aprs::formatUplink(const AX25Msg &packet, const UplinkPacket &uplink, const char *station,
                              bool returnPath, char *out, size_t capacity)
{
    LineWriter line(out, capacity);
    if (!uplink.origin.empty())
    {
        line.append(uplink.origin);
    }
    else
    {
        appendAddress(line, packet.src);
        line.append('>');
        appendAddress(line, packet.dst);
        for (int i = 0; i < packet.rpt_count; ++i)
        {
            line.append(',');
            appendAddress(line, packet.rpt_list[i]);
            if (packet.rpt_flags & (1u << i))
                line.append('*');
        }
    }
    line.append(returnPath ? ",qAR," : ",qAO,").append(station).append(':').append(uplink.payload);
    return line.length();
}
