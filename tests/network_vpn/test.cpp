// The start of the tunnel: what must be ready before it, and what a failure leaves alone.
#include "wireguard_vpn.h"
#include "main.h"
#include <Arduino.h>
#include <WiFi.h>
#include <cassert>
#include <cstdio>
#include <cstring>
extern "C" {
#include "wireguardif.h"
#include "wireguard-platform.h"
}

Configuration config;
WiFiMock WiFi;
bool coreLocked = false;
uint32_t now = 1000;
bool randomFails = false, netifFails = false;
bool randomReady = false;
time_t handshake = 0;
int netifs = 0, peers = 0, connects = 0, changes = 0;

uint32_t millis() { return now; }
extern "C" {
int ipaddr_aton(const char *, ip_addr_t *address) { address->v4.addr = 1; return 1; }
err_t ip_input(void *, netif *) { return 0; }
netif *netif_add(netif *n, const ip4_addr_t *, const ip4_addr_t *, const ip4_addr_t *, void *,
                 netif_init_fn, netif_input_fn)
{
    assert(coreLocked);
    assert(randomReady); // wireguardif_init() makes a secret for the cookies.
    ++netifs;
    return netifFails ? nullptr : n;
}
void netif_set_up(netif *n) { assert(n && coreLocked); }

esp_err_t wireguard_platform_init()
{
    randomReady = !randomFails;
    return randomFails ? -1 : ESP_OK;
}
err_t wireguardif_init(netif *) { return 0; }
void wireguardif_peer_init(wireguardif_peer *peer) { *peer = {}; }
err_t wireguardif_add_peer(netif *n, wireguardif_peer *, uint8_t *index)
{
    assert(n);
    ++peers;
    *index = 0;
    return 0;
}
err_t wireguardif_connect(netif *n, uint8_t) { assert(n); ++connects; return 0; }
time_t wireguardif_latest_handshake(netif *n, uint8_t index) { assert(n && coreLocked && index == 0); return handshake; }
err_t wireguardif_changedevice(netif *n) { assert(n && coreLocked); ++changes; return 0; }
}

int main()
{
    using namespace fw::network;
    config.vpn = false;
    vpnClockSet();
    assert(!wireguard_active() && netifs == 0);
    config.vpn = true;

    randomFails = true;
    vpnClockSet();
    assert(!wireguard_active() && netifs == 0 && peers == 0);
    randomFails = false;

    // lwIP refuses the interface, for example because of a wrong private key.
    netifFails = true;
    vpnClockSet();
    assert(!wireguard_connected());
    assert(!coreLocked && !wireguard_active() && netifs == 1 && peers == 0 && connects == 0);
    now += 20000;
    vpnService();
    assert(changes == 0);
    netifFails = false;

    vpnClockSet();
    assert(!coreLocked && wireguard_active() && netifs == 2 && peers == 1 && connects == 1);
    // The interface alone is no connection, and an old answer of the server is none either.
    assert(!wireguard_connected() && !coreLocked);
    handshake = time(nullptr) - 185;
    assert(wireguard_connected() && !coreLocked);
    handshake = time(nullptr) - 240;
    assert(!wireguard_connected());

    vpnClockSet(); // The clock is set once a day, the tunnel stays.
    assert(netifs == 2 && peers == 1);

    vpnRenewAt(now + 500);
    now += 600;
    vpnService();
    assert(!coreLocked && changes == 1);
    puts("VPN start passed");
}
