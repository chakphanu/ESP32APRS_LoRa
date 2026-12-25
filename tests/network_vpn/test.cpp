// The start of the tunnel: what must be ready before it, and what a failure leaves alone.
#include "wireguard_vpn.h"
#include "main.h"
#include <Arduino.h>
#include <WiFi.h>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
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

std::vector<std::string> said;

uint32_t millis() { return now; }
void logLine(char level, const char *format, ...)
{
    char text[160];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    said.push_back(std::string(1, level) + " " + text);
}

// One pass of the network task, a while later.
static void pass(uint32_t laterMs)
{
    now += laterMs;
    fw::network::vpnService();
    assert(!coreLocked);
}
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

    // Without an address of the server there is no tunnel, and it is asked for again: after
    // a minute, then after twice the wait, up to ten minutes.
    WiFi.known = false;
    WiFi.lookups = 0;
    said.clear();
    vpnClockSet();
    pass(59000);
    assert(WiFi.lookups == 1 && netifs == 1 && !wireguard_active());
    assert(said.size() == 1 && said[0] == "W VPN: no address found for 192.0.2.1");
    pass(1000);
    assert(WiFi.lookups == 2);
    pass(119000);
    assert(WiFi.lookups == 2);
    pass(1000);
    assert(WiFi.lookups == 3);
    for (int i = 0; i < 24 * 60; ++i)
        pass(60000);
    assert(WiFi.lookups >= 145 && WiFi.lookups <= 148 && netifs == 1 && peers == 0);
    // Without an uplink nothing is asked, and nothing is said. Nor when the VPN is off.
    WiFi.up = false;
    WiFi.lookups = 0;
    said.clear();
    pass(600000);
    pass(600000);
    WiFi.up = true;
    config.vpn = false;
    pass(600000);
    assert(!WiFi.lookups && said.empty());
    config.vpn = true;

    WiFi.known = true;
    pass(600000);
    assert(!coreLocked && wireguard_active() && netifs == 2 && peers == 1 && connects == 1);
    // The interface alone is no connection, and an old answer of the server is none either.
    assert(!wireguard_connected() && !coreLocked);
    handshake = time(nullptr) - 185;
    assert(wireguard_connected() && !coreLocked);
    handshake = time(nullptr) - 240;
    assert(!wireguard_connected());

    vpnClockSet(); // The clock is set once a day, the tunnel stays.
    assert(netifs == 2 && peers == 1 && WiFi.lookups == 1);

    vpnRenewAt(now + 500);
    now += 600;
    vpnService();
    assert(!coreLocked && changes == 1);

    // What the log tells: looked at every 5 s, also while nothing is to renew.
    handshake = 0;
    said.clear();
    for (int i = 0; i < 10; ++i)
        pass(5000);
    assert(said.empty()); // Not a minute since the setup.
    pass(5000);
    pass(5000);
    assert(said.size() == 1 && said[0] == "W VPN: no answer from 192.0.2.1:51820");
    // Each wait is twice the last one, up to ten minutes.
    pass(115000);
    assert(said.size() == 1);
    pass(5000);
    assert(said.size() == 2);
    said.clear();
    for (int i = 0; i < 24 * 720; ++i)
        pass(5000);
    assert(said.size() >= 143 && said.size() <= 146);

    handshake = time(nullptr) - 10;
    said.clear();
    pass(4999); // Not yet a look.
    pass(1);
    assert(said.size() == 1 && said[0] == "I VPN: the server answers");
    for (int i = 0; i < 30; ++i)
        pass(5000);
    assert(said.size() == 1);

    handshake = time(nullptr) - 300;
    said.clear();
    pass(5000);
    assert(said.size() == 1 && said[0] == "W VPN: the connection is lost");
    pass(55000);
    assert(said.size() == 1);
    pass(5000);
    assert(said.size() == 2 && said[1].rfind("W VPN: no answer from ", 0) == 0);
    handshake = time(nullptr);
    said.clear();
    pass(5000);
    assert(said.size() == 1 && said[0] == "I VPN: the server answers");

    // The name is that of the setup, not of what the pages hold now.
    std::strcpy(config.wg_peer_address, "other");
    handshake = 0;
    said.clear();
    pass(5000);
    pass(60000);
    assert(said.size() == 2 && said[1].find("192.0.2.1:51820") != std::string::npos);

    config.vpn = false;
    said.clear();
    pass(120000);
    assert(said.empty());
    puts("VPN start passed");
}
