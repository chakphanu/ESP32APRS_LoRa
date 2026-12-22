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

void OwnCalls::add(std::string_view callAndSsid)
{
    if (count == capacity || callAndSsid.empty() || callAndSsid.size() >= sizeof(calls[0]))
        return;
    std::memcpy(calls[count], callAndSsid.data(), callAndSsid.size());
    calls[count++][callAndSsid.size()] = 0;
}

void OwnCalls::add(const char *call, unsigned ssid)
{
    if (count < capacity && formatIgateCall(calls[count], call, ssid))
        ++count;
}

bool OwnCalls::has(std::string_view call) const
{
    return std::any_of(calls, calls + count, [&](const char *own) { return sameCall(own, call); });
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

uint64_t SentLines::keyOf(std::string_view line)
{
    // FNV-1a, 64 bits. Two different lines within the same 30 s practically never meet.
    uint64_t key = 14695981039346656037u;
    const auto mix = [&](std::string_view part) {
        for (unsigned char c : part)
            key = (key ^ c) * 1099511628211u;
    };
    const size_t info = std::min(line.find(':'), line.size());
    mix(line.substr(0, std::min(line.find(','), info)));
    mix(line.substr(info));
    return key ? key : 1;
}

bool SentLines::has(uint64_t key, uint32_t now) const
{
    return std::any_of(std::begin(rows), std::end(rows),
                       [&](const Row &row) { return row.key == key && now - row.sent <= keptS; });
}

void SentLines::add(uint64_t key, uint32_t now)
{
    Row *target = rows;
    for (Row &row : rows)
        if (target->key && (!row.key || row.sent < target->sent))
            target = &row;
    *target = {key, now};
}

Downlink judgeMessage(std::string_view info, const OwnCalls &own, const HeardStations &heard, uint32_t now)
{
    const std::string_view addressee = addresseeOf(info);
    if (own.has(addressee))
        return Downlink::OwnCall;
    return toEverybody(addressee) || heard.has(addressee, now) ? Downlink::Send : Downlink::NotHeard;
}

} // namespace fw::aprs
