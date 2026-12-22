#include "aprs/station.h"
#include "aprs/path.h"
#include "aprs/tx.h"
#include "config.h"
#include <cstring>

namespace {

fw::aprs::Route route(const char (&call)[10], uint8_t ssid, uint8_t pathIndex)
{
    return {std::string_view(call, strnlen(call, sizeof(call))), ssid, pathIndex, fw::aprs::getPathView(pathIndex)};
}

uint8_t channels(bool rf, bool inet, bool rf2)
{
    return (rf ? RF_CHANNEL : 0) | (inet ? INET_CHANNEL : 0) | (rf2 ? RF2_CHANNEL : 0);
}

// Boards with one radio have no such settings.
#ifdef RF2
#define SECOND_RADIO(field) config.field
#else
#define SECOND_RADIO(field) false
#endif

} // namespace

fw::aprs::Route fw::aprs::trackerRoute() { return route(config.trk_mycall, config.trk_ssid, config.trk_path); }
fw::aprs::Route fw::aprs::igateRoute() { return route(config.igate_mycall, config.igate_ssid, config.igate_path); }
fw::aprs::Route fw::aprs::digiRoute() { return route(config.digi_mycall, config.digi_ssid, config.digi_path); }
// The message call is stored with its SSID.
fw::aprs::Route fw::aprs::messageRoute() { return route(config.msg_mycall, 0, config.msg_path); }

uint8_t fw::aprs::trackerChannels()
{
    return channels(config.trk_loc2rf, config.trk_loc2inet, SECOND_RADIO(trk_loc2rf2));
}

uint8_t fw::aprs::igateChannels()
{
    return channels(config.igate_loc2rf, config.igate_loc2inet, SECOND_RADIO(igate_loc2rf2));
}

uint8_t fw::aprs::digiChannels()
{
    return channels(config.digi_loc2rf, config.digi_loc2inet, SECOND_RADIO(digi_loc2rf2));
}

uint8_t fw::aprs::messageChannels()
{
    return channels(config.msg_rf, config.msg_inet, SECOND_RADIO(msg_rf2));
}
