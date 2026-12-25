#pragma once

#include <stdint.h>

// The WireGuard tunnel. A build without the feature has no part of it: every call stands
// under fw::feature::vpn.
bool wireguard_active(); // The tunnel interface exists.
bool wireguard_connected(); // The server has answered lately. For tasks, not under a lock of the settings.

// For taskNetwork only.
namespace fw::network {

void vpnClockSet();             // The tunnel is set up once the time of day is known.
void vpnRenewAt(uint32_t atMs); // The uplink under the tunnel has changed.
void vpnService();              // In each pass with an uplink.

} // namespace fw::network
