#include "igate_uplink.h"
#include "aprs/line.h"
#include <strings.h>
#include <cstring>

// Check address tokens only. A payload may legitimately mention these words.
// https://www.aprs-is.net/IGateDetails.aspx
static bool internetMarker(const char *call, size_t len)
{
    return len == 5 && (!strncasecmp(call, "TCPIP", len) || !strncasecmp(call, "TCPXX", len));
}

static bool blockedHop(const char *call, size_t len)
{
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
        if (blockedHop(call, strlen(call)))
            return false;

        // The AX.25 decoder stores the H bit separately from the callsign.
        // Only the matching satellite hop can satisfy the repeat requirement.
        if (!(packet.rpt_flags & (1u << i)) &&
            (!strncmp(call, "RS0ISS", 6) || !strncmp(call, "YBOX", 4) ||
             !strncmp(call, "YBSAT", 5) || !strncmp(call, "PSAT", 4) ||
             !strncmp(call, "W3ADO", 5) || !strncmp(call, "BJ1SI", 5)))
            return false;
    }
    return true;
}

// A third-party packet carries a TNC2 header, not decoded AX.25 addresses.
// Validate the header in place so the original spelling and path survive.
static bool validInnerAddress(const char *begin, const char *end, bool source, bool hop)
{
    if (hop && end > begin && end[-1] == '*')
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
    return hop ? !blockedHop(begin, len) : !internetMarker(begin, len);
}

static bool validInnerHeader(const char *begin, const char *end)
{
    const char *sep = static_cast<const char *>(memchr(begin, '>', end - begin));
    if (!sep || !validInnerAddress(begin, sep, true, false))
        return false;

    bool hop = false;
    do
    {
        begin = sep + 1;
        sep = static_cast<const char *>(memchr(begin, ',', end - begin));
        if (!validInnerAddress(begin, sep ? sep : end, false, hop))
            return false;
        hop = true;
    } while (sep);
    return true;
}

bool fw::aprs::acceptUplink(const AX25Msg &packet, UplinkPacket &out)
{
    if (packet.ctrl != AX25_CTRL_UI || packet.pid != AX25_PID_NOLAYER3 ||
        packet.len == 0 || packet.len > sizeof(packet.info) ||
        packet.rpt_count > AX25_MAX_RPT || !gatePathAllowed(packet))
        return false;

    // Accept one trailing line ending. Never join payload fragments or change
    // whitespace. The network writer supplies the APRS-IS CRLF terminator.
    const char *data = reinterpret_cast<const char *>(packet.info);
    const char *end = data + packet.len;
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
        if (!colon || !validInnerHeader(inner, colon))
            return false;
        data = colon + 1;
    }
    if (data == end || *data == '?')
        return false;

    out.origin = inner ? std::string_view(inner, data - inner - 1) : std::string_view();
    out.payload = std::string_view(data, end - data);
    return true;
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
