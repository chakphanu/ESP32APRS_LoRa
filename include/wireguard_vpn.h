#pragma once

#include <stdint.h>

// The WireGuard tunnel. A build without the feature has no part of it: every call stands
// under fw::feature::vpn.
bool wireguard_active(); // The tunnel interface exists.
bool wireguard_connected(); // The server has answered lately. For tasks, not under a lock of the settings.

// How the tunnel is, for the pages. Waiting is for an uplink or the time of day.
enum class VpnState : uint8_t { Off, Waiting, Connecting, Online, Offline, NoAddress, BadKey };
struct VpnStatus
{
    VpnState state;
    int32_t handshakeAge; // seconds since the last one, -1 without one
    bool overlap;         // the tunnel has addresses of the network of the station
};
VpnStatus wireguard_status(); // As wireguard_connected().
void wireguard_reconnect();   // The network task starts the tunnel over.
// The public key of a private key, both in base64: what the server must know of
// this device. False, and an empty text, without a good key.
bool wireguard_public_key(const char *privateKey, char (&publicKey)[45]);

// For taskNetwork only.
namespace fw::network {

void vpnClockSet();             // The tunnel is set up once the time of day is known.
void vpnRenewAt(uint32_t atMs); // The uplink under the tunnel has changed.
void vpnService();              // In each pass with an uplink.
// Before the modem is ended: nothing is sent over its netif from the return on.
void vpnReleaseModem();

} // namespace fw::network
