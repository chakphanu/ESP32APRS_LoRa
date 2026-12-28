#pragma once

#include "network/modem.h"
#include "ppp_fsm.h"
#include "uplink_policy.h"

#ifdef PPPOS
// The network task publishes modem details. Only the event task updates the
// address during a session, so a slow modem query cannot restore a lost IP.
inline constexpr fw::network::ModemInfo idleModem{"N/A", "N/A", "N/A", "N/A", "N/A", 0, 0, 0, -127};
void publishPppDetails(const fw::network::ModemInfo &details);
void publishPppAddress(uint32_t ip, uint32_t gateway, uint32_t netmask);

// The event task only reports facts: a link lost, after which the next attempt waits delayMs,
// and whether the session stands.
void deferPppRestart(uint32_t delayMs);
void publishPppUp(bool up); // Also the owner, the network task.

// The owner closes the link before it takes the modem down: modemUp() stays false until it
// opens it again, whatever events come.
void closePppLink();
void openPppLink();
void publishPppState(const fw::network::PppStatus &status);

// The network task owns each attempt. A new one does not wait for the settings lock that
// held the last one back.
class PppRestart
{
public:
    PppRestart();
    void request(int16_t controller, fw::network::PppReason why = fw::network::PppReason::None);
    void service();
};

// One attempt: None when the session stands, else why not. SettingsBusy leaves it to be made
// again; every other outcome consumes the request, also disabled settings, a changed
// controller or the cooldown.
fw::network::PppReason PPPOS_Start(int16_t expectedController,
                                   fw::network::PppReason why = fw::network::PppReason::None);

// For the network task.
bool modemEnabled();
void resetPppStatus();
fw::network::Interface modemInterface(bool enabled);
#else
// Without a modem there is nothing to start again.
class PppRestart
{
public:
    void request(int16_t, fw::network::PppReason = fw::network::PppReason::None) {}
    void service() {}
};
inline bool modemEnabled() { return false; }
inline void resetPppStatus() {}
inline fw::network::Interface modemInterface(bool) { return {}; }
#endif
