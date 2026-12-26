#pragma once

#include "network/modem.h"
#include "uplink_policy.h"

#ifdef PPPOS
// The network task publishes modem details. Only the event task updates the
// address during a session, so a slow modem query cannot restore a lost IP.
inline constexpr fw::network::ModemInfo idleModem{"N/A", "N/A", "N/A", "N/A", "N/A", 0, 0, 0, -127};
void publishPppDetails(const fw::network::ModemInfo &details);
void publishPppAddress(uint32_t ip, uint32_t gateway, uint32_t netmask);

// The event callback may defer the normal disconnected retry.
void deferPppRestart(uint32_t delayMs);

// The network task owns each attempt and the pending busy-settings retry.
class PppRestart
{
public:
    void request(int16_t controller);
    void service();

private:
    uint32_t pendingSince_ = 0;
    int16_t pendingController_ = -1;
};

// False means the settings lock was busy. Every other outcome consumes
// the request, including disabled settings, a changed controller or cooldown.
bool PPPOS_Start(int16_t expectedController);

// For the network task.
bool modemEnabled();
void resetPppStatus();
fw::network::Interface modemInterface(bool enabled);
#else
// Without a modem there is nothing to start again.
class PppRestart
{
public:
    void request(int16_t) {}
    void service() {}
};
inline bool modemEnabled() { return false; }
inline void resetPppStatus() {}
inline fw::network::Interface modemInterface(bool) { return {}; }
#endif
