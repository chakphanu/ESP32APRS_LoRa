// The modem link as the network task and the consumers of its state use it.
#include "ppp_control.h"

#include "config.h"
#include "wireguard_vpn.h"
#include <ESP32Ping.h>
#include <IPAddress.h>
#include <PPP.h>
#include <lwip/netif.h>
#include <cstring>

namespace fw::network {

bool modemUp() { return PPP.connected(); }
int modemRssi() { return pppStatus.rssi; }
ModemInfo modemInfo() { return pppStatus; }

} // namespace fw::network

bool modemEnabled() { return config.ppp_enable; }

void resetPppStatus()
{
    pppStatus = {};
    strcpy(pppStatus.manufacturer, "N/A");
    strcpy(pppStatus.model, "N/A");
    strcpy(pppStatus.imei, "N/A");
    strcpy(pppStatus.imsi, "N/A");
    strcpy(pppStatus.oper, "N/A");
}

bool startVpnOverModem()
{
    if (!PPP.connected())
        return false;
    wireguard_setup((netif *)PPP.netif());
    return true;
}

fw::network::Interface modemInterface(bool enabled) { return {enabled, PPP.linkUp(), PPP.connected()}; }

bool pingModemItself()
{
    log_d("Ping PPP to %s", PPP.localIP().toString().c_str());
    const bool answered = PPP.linkUp() && ping_start(PPP.localIP(), 2, 0, 0, 30);
    log_d("PPP Ping %s", answered ? "Success!!" : "Fail!");
    return answered;
}
