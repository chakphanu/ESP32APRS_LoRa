#include "settings/groups.h"
#include "settings/placed.h"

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
    // What a server may want besides the keys. Each may stay empty.
    {"preshared_key", nullptr, Kind::Secret, 0, 0, Key, SETTINGS_MEMBER(Configuration, wg_preshared_key)},
    {"keepalive", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(Configuration, wg_keepalive)},
    {"allowed_ips", nullptr, Kind::Text, 0, 0, Network, SETTINGS_MEMBER(Configuration, wg_allowed_ips)},
    {"mtu", nullptr, Kind::Number, 0, 1420, Whole, SETTINGS_MEMBER(Configuration, wg_mtu)},
};
constexpr auto table = place(rows);
static_assert(table.size <= maxDraft);

// The network library stops the device when it gets a VPN without good keys, and
// again after each restart. So the VPN goes on only when all of it is there.
void narrow(unsigned index, const void *draft, Limits &limits)
{
    limits.needed = index && index < table.at("preshared_key") && table.flag(0, draft);
}

} // namespace

extern const Group vpnGroup = table.group(narrow);

} // namespace fw::settings
