#include "settings/groups.h"
#include "settings/placed.h"

#ifndef NO_WIREGUARD
namespace fw::settings {
namespace {

constexpr Field rows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, vpn)},
    {"server", nullptr, Kind::Text, 0, 0, Host, SETTINGS_MEMBER(Configuration, wg_peer_address)},
    {"port", nullptr, Kind::Number, 1, 65534, Whole, SETTINGS_MEMBER(Configuration, wg_port)}, // the own one is one higher
    {"vpn_address", nullptr, Kind::Text, 0, 0, Ip, SETTINGS_MEMBER(Configuration, wg_local_address)},
    {"netmask", nullptr, Kind::Text, 0, 0, Ip, SETTINGS_MEMBER(Configuration, wg_netmask_address)},
    {"gateway", nullptr, Kind::Text, 0, 0, Ip, SETTINGS_MEMBER(Configuration, wg_gw_address)},
    {"public_key", nullptr, Kind::Text, 0, 0, Key, SETTINGS_MEMBER(Configuration, wg_public_key)},
    {"private_key", nullptr, Kind::Secret, 0, 0, Key, SETTINGS_MEMBER(Configuration, wg_private_key)},
};
constexpr auto table = place(rows);
static_assert(table.size <= maxDraft);

// The network library stops the device when it gets a VPN without good keys, and
// again after each restart. So the VPN goes on only when all of it is there.
void narrow(unsigned index, const void *draft, Limits &limits)
{
    limits.needed = index && table.flag(0, draft);
}

} // namespace

extern const Group vpnGroup = table.group(narrow);

} // namespace fw::settings
#endif
