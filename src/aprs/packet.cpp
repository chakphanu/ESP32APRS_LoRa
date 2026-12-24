#include "aprs/packet.h"
#include <WString.h>

namespace {
bool appendAddress(String &line, const AX25Call &address)
{
    return line.concat(address.call) &&
           (!address.ssid || (line.concat('-') && line.concat(address.ssid)));
}

bool appendFrame(String &line, const AX25Msg &packet)
{
    if (!appendAddress(line, packet.src) || !line.concat('>') ||
        !appendAddress(line, packet.dst))
        return false;

    for (unsigned i = 0; i < packet.rpt_count; ++i)
    {
        if (!line.concat(',') || !appendAddress(line, packet.rpt_list[i]))
            return false;
        if ((packet.rpt_flags & (1u << i)) && !line.concat('*'))
            return false;
    }
    return line.concat(':') &&
           line.concat(reinterpret_cast<const char *>(packet.info), packet.len);
}
} // namespace

int packet2Raw(String &line, const AX25Msg &packet, size_t shortestInfo)
{
    line.clear();
    if (packet.len < shortestInfo || packet.len > AX25_MAX_INFO_LEN ||
        packet.rpt_count > AX25_MAX_RPT)
        return 0;
    if (!appendFrame(line, packet))
    {
        line.clear();
        return 0;
    }
    return line.length();
}
