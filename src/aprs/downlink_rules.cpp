#include "downlink_rules.h"
#include "igate_identity.h"
#include <algorithm>
#include <cstring>
#include <strings.h>

namespace fw::aprs {

namespace {

bool sameCall(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && !strncasecmp(a.data(), b.data(), a.size());
}

bool fromInternet(const AX25Call &call) { return !strcasecmp(call.call, "TCPIP") || !strcasecmp(call.call, "TCPXX"); }

// Bulletins, announcements and those of the National Weather Service (APRS101 chapter 14)
// name no station.
bool toEverybody(std::string_view addressee)
{
    return addressee.substr(0, 3) == "BLN" || addressee.substr(0, 4) == "NWS-";
}

} // namespace

void HeardStations::add(std::string_view call, uint32_t now)
{
    if (call.empty() || call.size() >= sizeof(Row::call))
        return;
    Row *target = rows;
    for (Row &row : rows)
    {
        if (sameCall(row.call, call))
        {
            row.seen = now;
            return;
        }
        if (target->call[0] && (!row.call[0] || row.seen < target->seen))
            target = &row;
    }
    std::memcpy(target->call, call.data(), call.size());
    target->call[call.size()] = 0;
    target->seen = now;
}

bool HeardStations::has(std::string_view call, uint32_t now) const
{
    return !call.empty() && std::any_of(std::begin(rows), std::end(rows), [&](const Row &row) {
        return sameCall(row.call, call) && now - row.seen <= keptS;
    });
}

std::string_view heardStation(const AX25Msg &packet, char (&call)[10])
{
    if (fromInternet(packet.src) || std::any_of(packet.rpt_list, packet.rpt_list + packet.rpt_count, fromInternet) ||
        !formatIgateCall(call, packet.src.call, packet.src.ssid))
        return {};
    return call;
}

std::string_view addresseeOf(std::string_view info)
{
    constexpr size_t width = 9;
    if (info.size() < width + 2 || info[0] != ':' || info[width + 1] != ':')
        return {};
    std::string_view name = info.substr(1, width);
    while (!name.empty() && name.back() == ' ')
        name.remove_suffix(1);
    return name;
}

Downlink judgeMessage(std::string_view info, const HeardStations &heard, uint32_t now)
{
    const std::string_view addressee = addresseeOf(info);
    return toEverybody(addressee) || heard.has(addressee, now) ? Downlink::Send : Downlink::NotHeard;
}

} // namespace fw::aprs
