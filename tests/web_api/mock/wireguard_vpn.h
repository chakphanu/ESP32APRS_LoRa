#pragma once
#include <cstdint>
bool wireguard_active();
bool wireguard_connected();
enum class VpnState : uint8_t { Off, Waiting, Connecting, Online, Offline, NoAddress, BadKey };
struct VpnStatus
{
    VpnState state;
    int32_t handshakeAge;
    bool overlap;
};
VpnStatus wireguard_status();
