// The modem link as the network task uses it.
#include "ppp_control.h"

#ifdef PPPOS
#include "config.h"
#include "config/serial_settings.h"
#include "wireguard_vpn.h"
#include <ESP32Ping.h>
#include <IPAddress.h>
#include <PPP.h>
#include <lwip/netif.h>
#include <cstring>

bool modemEnabled() { return config.ppp_enable; }

void resetPppStatus()
{
    memset(&pppStatus, 0, sizeof(pppType));
    strcpy(pppStatus.manufacturer, "N/A");
    strcpy(pppStatus.model, "N/A");
    strcpy(pppStatus.imei, "N/A");
    strcpy(pppStatus.imsi, "N/A");
    strcpy(pppStatus.oper, "N/A");
    pppStatus.rssi= -127;
    pppStatus.ip = 0;
    pppStatus.gateway = 0;
}

bool startVpnOverModem()
{
    if (!PPP.connected())
        return false;
    wireguard_setup((netif *)PPP.netif());
    return true;
}

// Ping through the modem and then an address of the Internet. Without an answer from
// there, connect again on each side that had answered.
void checkModemLink(PppRestart &pppRestart, bool wifiAnswered, void (&reconnectWifi)())
{
    bool pppAnswered = false;
    const int16_t pppController = fw::settings::serialSettings().externalUart;
    if (pppController >= 0)
    {
        if (PPP.connected())
        {
            // IPAddress pppIP(pppStatus.ip);
            log_d("Ping PPP to %s", PPP.localIP().toString().c_str());
            if ((PPP.linkUp() == true) && (ping_start(PPP.localIP(), 2, 0, 0, 30) == true))
            {
                pppAnswered = true;
                log_d("PPP Ping Success!!");
            }
            else
            {
                log_d("PPP Ping Fail!");
                pppRestart.request(pppController);
            }
        }
    }
    IPAddress googleIP;
    googleIP.fromString("8.8.8.8");
    if (ping_start(googleIP, 2, 0, 0, 10) == true)
    {
        log_d("Ping Google Success!!\n");
    }
    else
    {
        log_d("Ping Google Fail!\n");
        if (wifiAnswered)
        {
            reconnectWifi();
        }
        if (pppAnswered)
        {
            pppRestart.request(pppController);
        }
    }
}
#endif
