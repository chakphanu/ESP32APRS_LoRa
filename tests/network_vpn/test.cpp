// The start of the tunnel: what must be ready before it, and what a failure leaves alone.
#include "sodium.h"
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
int netifs = 0, peers = 0, connects = 0, changes = 0, moves = 0;
bool noLink = false; // The library finds no link to move the tunnel to.
netif *tunnel = nullptr;
netif *netif_list = nullptr;
int boundTo = 0;    // The netif index of the socket of the tunnel.
int releases = 0;   // Times that the tunnel let go of it.
std::vector<uint8_t> asked;
wireguardif_peer added; // the last peer, and its preshared key
uint8_t addedKey[32];
ip_addr_t endpoint;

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
int ipaddr_aton(const char *text, ip_addr_t *address)
{
    unsigned a, b, c, d;
    if (std::sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4)
        return 0;
    IP_ADDR4(address, a, b, c, d);
    return 1;
}
bool wireguard_base64_decode(const char *text, uint8_t *out, size_t *length)
{
    if (std::strlen(text) != 44 || *length < 32)
        return false;
    std::memset(out, text[0], 32);
    *length = 32;
    return true;
}
// The curve is the library's: here the answer only shows what went in.
int crypto_scalarmult_curve25519_base(uint8_t *out, const uint8_t *scalar)
{
    for (int i = 0; i < 32; ++i)
        out[i] = scalar[i] + 1;
    return 0;
}
bool wireguard_base64_encode(const uint8_t *in, size_t inlen, char *out, size_t *length)
{
    assert(inlen == 32 && *length >= 45);
    std::memset(out, in[0], 43);
    std::strcpy(out + 43, "=");
    *length = 44;
    return true;
}
err_t ip_input(void *, netif *) { return 0; }
netif *netif_add(netif *n, const ip4_addr_t *, const ip4_addr_t *, const ip4_addr_t *, void *,
                 netif_init_fn, netif_input_fn)
{
    assert(coreLocked);
    assert(randomReady); // wireguardif_init() makes a secret for the cookies.
    ++netifs;
    if (netifFails)
        return nullptr;
    n->mtu = WIREGUARDIF_MTU; // as wireguardif_init() does
    return tunnel = n;
}
void netif_set_up(netif *n) { assert(n && coreLocked); }

esp_err_t wireguard_platform_init()
{
    randomReady = !randomFails;
    return randomFails ? -1 : ESP_OK;
}
err_t wireguardif_init(netif *) { return 0; }
void wireguardif_peer_init(wireguardif_peer *peer) { *peer = {}; }
err_t wireguardif_add_peer(netif *n, wireguardif_peer *peer, uint8_t *index)
{
    assert(n);
    added = *peer;
    if (peer->preshared_key)
        std::memcpy(addedKey, peer->preshared_key, sizeof(addedKey));
    ++peers;
    *index = 0;
    return 0;
}
err_t wireguardif_connect(netif *n, uint8_t) { assert(n); ++connects; return 0; }
time_t wireguardif_latest_handshake(netif *n, uint8_t index) { assert(n && coreLocked && index == 0); return handshake; }
err_t wireguardif_changedevice(netif *n) { assert(n && coreLocked); ++changes; return noLink ? -1 : 0; }
bool wireguardif_release(netif *n, uint8_t index)
{
    assert(n == tunnel && coreLocked && index);
    asked.push_back(index);
    if (index != boundTo)
        return false;
    ++releases;
    return true;
}
err_t wireguardif_update_endpoint(netif *n, uint8_t, const ip_addr_t *address, uint16_t port)
{
    assert(n && coreLocked && port == 51820);
    endpoint = *address;
    ++moves;
    return 0;
}
}

// The tunnel is set up once in a run, so each setup with other values has a run of its own.
static void testServerWishes(const char *allowed, uint32_t address, uint32_t mask, uint16_t mtu, uint16_t used)
{
    config.wg_mtu = mtu;
    std::memset(config.wg_preshared_key, 'k', 43), std::strcpy(config.wg_preshared_key + 43, "=");
    config.wg_keepalive = 25;
    std::strcpy(config.wg_allowed_ips, allowed);
    fw::network::vpnClockSet();
    assert(added.preshared_key && addedKey[0] == 'k' && addedKey[31] == 'k' && added.keep_alive == 25);
    assert(added.allowed_ip.v4.addr == address && added.allowed_mask.v4.addr == mask);
    assert(tunnel && tunnel->mtu == used); // lwIP tells the other side of a TCP connection by it.
    puts("VPN server wishes passed");
}

int main(int argc, char **argv)
{
    using namespace fw::network;
    if (argc > 1 && std::string(argv[1]) == "host")
        return testServerWishes("10.66.0.1/32", 10u | 66u << 8 | 1u << 24, 0xFFFFFFFFu, 1280, 1280), 0;
    if (argc > 1)
        return testServerWishes("10.66.0.0/24", 10u | 66u << 8, 0x00FFFFFFu, 100, 576), 0;
    // The public key that the server must know, from the private one.
    char own[45];
    assert(wireguard_public_key((std::string(43, 'a') + "=").c_str(), own) && std::string(own) == std::string(43, 'b') + "=");
    assert(!wireguard_public_key("", own) && !own[0]);
    assert(!wireguard_public_key("short", own) && !own[0]);

    config.vpn = false;
    vpnReleaseModem(); // No tunnel, nothing to let go of.
    vpnClockSet();
    assert(!wireguard_active() && netifs == 0);
    assert(wireguard_status().state == VpnState::Off);
    config.vpn = true;
    assert(wireguard_status().state == VpnState::Waiting && wireguard_status().handshakeAge == -1);

    randomFails = true;
    vpnClockSet();
    assert(!wireguard_active() && netifs == 0 && peers == 0);
    randomFails = false;

    // lwIP refuses the interface, for example because of a wrong private key.
    netifFails = true;
    vpnClockSet();
    assert(!wireguard_connected());
    assert(!coreLocked && !wireguard_active() && netifs == 1 && peers == 0 && connects == 0);
    assert(wireguard_status().state == VpnState::BadKey);
    now += 20000;
    vpnService();
    assert(changes == 0);
    netifFails = false;

    // Without an address of the server there is no tunnel, and it is asked for again: after
    // 2 s, then after twice the wait, up to a minute.
    WiFi.known = false;
    WiFi.lookups = 0;
    said.clear();
    vpnClockSet();
    pass(1999);
    assert(WiFi.lookups == 1 && netifs == 1 && !wireguard_active());
    assert(said.size() == 1 && said[0] == "W VPN: no address found for 192.0.2.1");
    assert(wireguard_status().state == VpnState::NoAddress);
    pass(1);
    assert(WiFi.lookups == 2);
    pass(3999);
    assert(WiFi.lookups == 2);
    pass(1);
    assert(WiFi.lookups == 3);
    for (int i = 0; i < 24 * 3600; ++i)
        pass(1000);
    assert(WiFi.lookups >= 1440 && WiFi.lookups <= 1446 && netifs == 1 && peers == 0);
    // Without an uplink nothing is asked, and nothing is said. Nor when the VPN is off.
    WiFi.up = false;
    WiFi.lookups = 0;
    said.clear();
    pass(600000);
    pass(600000);
    assert(wireguard_status().state == VpnState::Waiting);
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
    handshake = 0;
    assert(wireguard_status().state == VpnState::Connecting && wireguard_status().handshakeAge == -1 && !coreLocked);
    handshake = time(nullptr) - 185;
    assert(wireguard_connected() && !coreLocked);
    assert(wireguard_status().state == VpnState::Online && wireguard_status().handshakeAge >= 185);
    handshake = time(nullptr) - 240;
    assert(!wireguard_connected());
    assert(wireguard_status().state == VpnState::Offline && wireguard_status().handshakeAge >= 240);
    WiFi.up = false; // Without an uplink it waits for one.
    assert(wireguard_status().state == VpnState::Waiting);
    WiFi.up = true;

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

    // A tunnel in the addresses of the network of the station would hide a part of it.
    assert(!wireguard_status().overlap);
    WiFi.lan = "10.0.0.7";
    pass(5000);
    assert(wireguard_status().overlap);
    WiFi.lan = "192.168.7.20";
    pass(5000);
    assert(!wireguard_status().overlap);
    // On request the tunnel starts over at once.
    const int before = connects, changed = changes;
    wireguard_reconnect();
    pass(1);
    assert(connects == before + 1 && changes == changed + 1);
    pass(1);
    assert(connects == before + 1);
    // Without a link to move to, the server is not addressed, and it is tried again.
    noLink = true;
    const int unmoved = connects;
    vpnRenewAt(now);
    pass(1);
    assert(changes == changed + 2 && connects == unmoved);
    pass(9000);
    assert(changes == changed + 2);
    pass(1001);
    assert(changes == changed + 3 && connects == unmoved);
    noLink = false;
    pass(10001);
    assert(changes == changed + 4 && connects == unmoved + 1);
    pass(10001);
    assert(changes == changed + 4);

    // Before the modem is ended only a tunnel on its netif lets go.
    static netif loop{nullptr, 0, {'l', 'o'}, 0, nullptr}, station{nullptr, 0, {'s', 't'}, 1, &loop},
        modem{nullptr, 0, {'p', 'p'}, 4, &station};
    netif_list = &station; // no modem netif
    fw::network::vpnReleaseModem();
    assert(!coreLocked && asked.empty());
    netif_list = &modem;
    boundTo = 2; // on the station
    said.clear();
    fw::network::vpnReleaseModem();
    assert(!coreLocked && asked == std::vector<uint8_t>{5} && releases == 0 && said.empty());
    boundTo = 5;
    // With the station up no event of the modem asks for the renewal.
    int held = changes;
    fw::network::vpnReleaseModem();
    assert(!coreLocked && releases == 1 && said.size() == 1 && said[0] == "I VPN: off the modem");
    pass(2999);
    assert(changes == held);
    pass(1);
    assert(changes == held + 1);
    pass(60000);
    assert(changes == held + 1);
    WiFi.up = false;
    fw::network::vpnReleaseModem();
    assert(!coreLocked && releases == 2);
    WiFi.up = true;
    netif_list = nullptr;
    // The pages see what they saw before: the uplink and the last answer of the server.
    handshake = 0;
    assert(wireguard_status().state == VpnState::Connecting);
    handshake = time(nullptr);
    assert(wireguard_status().state == VpnState::Online);
    handshake = time(nullptr) - 300;
    assert(wireguard_status().state == VpnState::Offline);
    WiFi.up = false;
    assert(wireguard_status().state == VpnState::Waiting);
    WiFi.up = true;
    // It stays released until the renewal that the link of the new session asks for.
    held = changes;
    pass(60000);
    assert(changes == held);
    noLink = true;
    vpnRenewAt(now + 3000);
    pass(2999);
    assert(changes == held);
    pass(1);
    assert(changes == held + 1);
    pass(10000);
    assert(changes == held + 2);
    noLink = false;
    const int before_renewal = connects;
    pass(10000);
    assert(changes == held + 3 && connects == before_renewal + 1);
    pass(10000);
    assert(changes == held + 3);

    handshake = 0;
    config.vpn = false;
    said.clear();
    pass(120000);
    assert(said.empty());

    // The first tunnel had no preshared key, no keepalive and every address behind it.
    assert(!added.preshared_key && added.keep_alive == 0 && added.allowed_ip.v4.addr == 0 && added.allowed_mask.v4.addr == 0);
    assert(tunnel->mtu == 1420);
    config.vpn = true;
    std::strcpy(config.wg_peer_address, "192.0.2.1");

    // With no answer the name is asked again every 5 minutes; a new address is taken over.
    handshake = 0;
    moves = 0;
    WiFi.lookups = 0;
    const int connected = connects;
    for (int i = 0; i < 61; ++i)
        pass(5000);
    assert(WiFi.lookups == 1 && moves == 0 && connects == connected);
    WiFi.server = "192.0.2.9";
    for (int i = 0; i < 60; ++i)
        pass(5000);
    assert(WiFi.lookups == 2 && moves == 1 && connects == connected + 1 && endpoint.v4.addr == (192u | 0 << 8 | 2u << 16 | 9u << 24));
    // While the server answers, nobody asks.
    handshake = time(nullptr);
    for (int i = 0; i < 200; ++i)
    {
        handshake = time(nullptr);
        pass(5000);
    }
    assert(WiFi.lookups == 2);
    // After the uplink has changed it asks at once and starts over.
    vpnRenewAt(now);
    pass(1);
    assert(WiFi.lookups == 3 && connects == connected + 2);

    puts("VPN start passed");
}
