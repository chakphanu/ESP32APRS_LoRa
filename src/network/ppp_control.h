#pragma once

#include "network/modem.h"
#include "uplink_policy.h"

#ifdef PPPOS
extern fw::network::ModemInfo pppStatus; // Defined by the adapter.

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
bool startVpnOverModem(); // True when the tunnel is set up over the modem.
fw::network::Interface modemInterface(bool enabled);
bool pingModemItself(); // Its own address, while the netif is up.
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
inline bool startVpnOverModem() { return false; }
inline fw::network::Interface modemInterface(bool) { return {}; }
inline bool pingModemItself() { return false; }
#endif
