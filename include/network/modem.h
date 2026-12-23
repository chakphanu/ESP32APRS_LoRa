#pragma once

#include <stdint.h>

// The modem as code outside the network domain sees it, without vendor types.
namespace fw::network {

struct ModemInfo
{
    char manufacturer[20];
    char model[20];
    char imei[16];
    char oper[20];
    char imsi[16];
    uint32_t ip;
    uint32_t gateway;
    uint32_t netmask;
    int rssi = -127; // dBm, -127 is unknown.
};

#ifdef PPPOS
bool modemUp(); // The PPP session carries IP traffic.
int modemRssi();
ModemInfo modemInfo();
#else
inline bool modemUp() { return false; }
inline int modemRssi() { return -127; }
inline ModemInfo modemInfo() { return {}; }
#endif

} // namespace fw::network
