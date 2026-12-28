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

// How the link is, for the pages: the names of a phase and of a reason, "" without one, and
// the seconds to the next attempt, -1 if none is scheduled.
struct ModemState
{
    const char *phase;
    const char *reason;
    int32_t retrySeconds;
};

#ifdef PPPOS
bool modemUp(); // The PPP session carries IP traffic. For any task: it does not ask the driver.
int modemRssi();
ModemInfo modemInfo();
ModemState modemState();
#else
inline bool modemUp() { return false; }
inline int modemRssi() { return -127; }
inline ModemInfo modemInfo() { return {}; }
inline ModemState modemState() { return {"off", "", -1}; }
#endif

} // namespace fw::network
