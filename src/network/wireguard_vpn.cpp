// The WireGuard tunnel. Built only with the feature, see include/wireguard_vpn.h.
#include "wireguard_vpn.h"
#include "main.h"
#include "millis_timer.h"
#include "network/modem.h"
#include "vpn_fsm.h"
#include <Arduino.h>
#include <WiFi.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <lwip/tcpip.h>
#include <sodium.h>

extern "C" {
#include "wireguardif.h"
#include "wireguard.h"
#include "wireguard-platform.h"
}

using fw::network::VpnCore;
using fw::network::VpnPhase;
using fw::network::VpnReason;

namespace {

struct netif wg_netif_struct = {};
struct netif *wg_netif = NULL;
uint8_t wireguard_peer_index_local = WIREGUARDIF_INVALID_INDEX;
MillisTimer renewTimer;

VpnCore tunnel; // Only taskNetwork uses it.
std::atomic<uint16_t> shownState{0}; // Its phase and reason, for the pages.

void publish()
{
    shownState = static_cast<uint16_t>(static_cast<unsigned>(tunnel.phase()) << 8 | static_cast<unsigned>(tunnel.reason()));
}

// What the log tells about the server. The names are those of the setup.
char peerName[sizeof(config.wg_peer_address)];
uint16_t peerPort;
uint32_t lookedMs, warnedMs;
constexpr uint32_t firstWarnMs = 60000, longestWarnMs = 600000;
uint32_t warnEveryMs = firstWarnMs; // Doubles with each warning.

// While the tunnel waits for an uplink and the address of its server.
MillisTimer setUpTimer;
constexpr uint32_t firstSetUpMs = 2000, longestSetUpMs = 60000;
uint32_t setUpAgainMs = firstSetUpMs; // Doubles with each failure.

// For wireguard_status().
bool overlap = false;
uint32_t tunnelAddress, tunnelMask;
std::atomic<bool> reconnectAsked{false};
// WireGuard makes new keys every 180 s and asks for them again every 5 s.
constexpr time_t longestSilence = 210;

void lookForOverlap()
{
    ip_addr_t lan, mask;
    IP_ADDR4(&lan, 0, 0, 0, 0);
    IP_ADDR4(&mask, 0, 0, 0, 0);
    overlap = WiFi.isConnected() && ipaddr_aton(WiFi.localIP().toString().c_str(), &lan) &&
              ipaddr_aton(WiFi.subnetMask().toString().c_str(), &mask) &&
              !((ip_2_ip4(&lan)->addr ^ tunnelAddress) & ip_2_ip4(&mask)->addr & tunnelMask);
}

// The address that the name of the server led to, and when it was last asked.
uint32_t serverAddress;
uint32_t askedMs;
constexpr uint32_t askAgainMs = 300000; // while the server does not answer

// "a.b.c.d/n", empty or anything else: every address is behind the server.
void allowedNetwork(const char *text, ip_addr_t &address, ip_addr_t &mask)
{
    IP_ADDR4(&address, 0, 0, 0, 0);
    IP_ADDR4(&mask, 0, 0, 0, 0);
    const char *const slash = std::strchr(text, '/');
    char host[16];
    if (slash == nullptr || slash - text >= static_cast<int>(sizeof(host)))
        return;
    snprintf(host, sizeof(host), "%.*s", static_cast<int>(slash - text), text);
    const int prefix = std::atoi(slash + 1);
    if (prefix < 1 || prefix > 32 || !ipaddr_aton(host, &address))
        return;
    const uint32_t bits = 0xFFFFFFFFu << (32 - prefix);
    IP_ADDR4(&mask, bits >> 24, bits >> 16 & 255, bits >> 8 & 255, bits & 255);
}

// None when the tunnel is made, else why not.
VpnReason setUp(const IPAddress &hostIp)
{
    struct wireguardif_init_data wg;
    struct wireguardif_peer peer;
    ip_addr_t ipaddr;
    ip_addr_t netmask;
    ip_addr_t gateway;
    ip_addr_t peer_address;

    ipaddr_aton(config.wg_local_address,&ipaddr);
    ipaddr_aton(config.wg_netmask_address,&netmask);
    ipaddr_aton(config.wg_gw_address,&gateway);
    ipaddr_aton(hostIp.toString().c_str(), &peer_address);
    tunnelAddress = ip_2_ip4(&ipaddr)->addr;
    tunnelMask = ip_2_ip4(&netmask)->addr;
    // Setup the WireGuard device structure
    wg.private_key = config.wg_private_key;
    wg.listen_port = config.wg_port+1;
    wg.bind_netif = NULL; // NB! not working on ESP32 even if set!

    if(wg_netif==NULL){
        // The random numbers of the keys. Without this mbedTLS calls an entropy source that is not there.
        if (wireguard_platform_init() != ESP_OK)
        {
            log_e("VPN: no random numbers");
            return VpnReason::NoRandom;
        }
        // Register the new WireGuard network interface with lwIP
        LOCK_TCPIP_CORE();
        wg_netif = netif_add(&wg_netif_struct, ip_2_ip4(&ipaddr), ip_2_ip4(&netmask), ip_2_ip4(&gateway), &wg, &wireguardif_init, &ip_input);
        // Mark the interface as administratively up, link up flag is set automatically when peer connects
        if (wg_netif != NULL)
        {
            // Smaller for a way that loses full packets. TCP tells the other side as well.
            if (config.wg_mtu)
                wg_netif->mtu = std::clamp<uint16_t>(config.wg_mtu, 576, WIREGUARDIF_MTU);
            netif_set_up(wg_netif);
        }
        UNLOCK_TCPIP_CORE();
        if (wg_netif == NULL)
        {
            log_e("VPN: no tunnel, check the private key");
            return VpnReason::BadKey;
        }
    }

    // Initialise the first WireGuard peer structure
    wireguardif_peer_init(&peer);
    peer.public_key = config.wg_public_key;
    uint8_t preshared[32]; // the peer keeps a copy
    size_t length = sizeof(preshared);
    if (config.wg_preshared_key[0])
    {
        if (!wireguard_base64_decode(config.wg_preshared_key, preshared, &length) || length != sizeof(preshared))
        {
            log_e("VPN: check the preshared key");
            return VpnReason::BadKey;
        }
        peer.preshared_key = preshared;
    }
    peer.keep_alive = config.wg_keepalive;
    allowedNetwork(config.wg_allowed_ips, peer.allowed_ip, peer.allowed_mask);

    // If we know the endpoint's address can add here
    ip_addr_set(&peer.endpoint_ip, &peer_address);
    peer.endport_port = config.wg_port;

    // Register the new WireGuard peer with the netwok interface
    wireguardif_add_peer(wg_netif, &peer, &wireguard_peer_index_local);

    if ((wireguard_peer_index_local != WIREGUARDIF_INVALID_INDEX) && !ip_addr_isany(&peer.endpoint_ip))
    {
        // Start outbound connection to peer
        wireguardif_connect(wg_netif, wireguard_peer_index_local);
    }

    snprintf(peerName, sizeof(peerName), "%s", config.wg_peer_address);
    peerPort = config.wg_port;
    serverAddress = ip_2_ip4(&peer_address)->addr;
    lookedMs = warnedMs = askedMs = millis();
    warnEveryMs = firstWarnMs;
    lookForOverlap();
    return VpnReason::None;
}

uint32_t twice(uint32_t waitMs, uint32_t longestMs) { return waitMs < longestMs / 2 ? waitMs * 2 : longestMs; }

void trySetUp()
{
    IPAddress server;
    const bool uplink = WiFi.isConnected() || fw::network::modemUp();
    if (uplink && WiFi.hostByName(config.wg_peer_address, server))
    {
        tunnel.setUp(setUp(server), millis());
        publish();
        return;
    }
    tunnel.waitForSetUp(uplink ? VpnReason::NoAddress : VpnReason::NoUplink, millis());
    publish();
    if (uplink)
        log_w("VPN: no address found for %s", config.wg_peer_address);
    setUpTimer.restart(millis(), setUpAgainMs);
    setUpAgainMs = twice(setUpAgainMs, longestSetUpMs);
}

// The name of the server may lead elsewhere by now. A new address is taken over;
// the tunnel also starts over if asked for.
void askForServer(bool startOver)
{
    askedMs = millis();
    if (wg_netif == NULL || wireguard_peer_index_local == WIREGUARDIF_INVALID_INDEX)
        return;
    IPAddress server;
    ip_addr_t address;
    IP_ADDR4(&address, 0, 0, 0, 0);
    if (WiFi.hostByName(peerName, server))
        ipaddr_aton(server.toString().c_str(), &address);
    const bool moved = !ip_addr_isany(&address) && ip_2_ip4(&address)->addr != serverAddress;
    if (!moved && !startOver)
        return;
    LOCK_TCPIP_CORE();
    if (moved)
    {
        serverAddress = ip_2_ip4(&address)->addr;
        wireguardif_update_endpoint(wg_netif, wireguard_peer_index_local, &address, peerPort);
    }
    wireguardif_connect(wg_netif, wireguard_peer_index_local);
    UNLOCK_TCPIP_CORE();
}

// Tells in the log whether the server answers, looked at every 5 s.
void watchServer()
{
    const uint32_t now = millis();
    if (!config.vpn || wg_netif == NULL || now - lookedMs < 5000)
        return;
    lookedMs = now;
    lookForOverlap();
    const bool answers = wireguard_connected();
    if (!answers && now - askedMs >= askAgainMs)
        askForServer(false);
    if (tunnel.answers(answers, now))
    {
        publish();
        warnedMs = now;
        warnEveryMs = firstWarnMs;
        if (answers)
            log_i("VPN: the server answers");
        else
            log_w("VPN: the connection is lost");
    }
    else if (!answers && now - warnedMs >= warnEveryMs)
    {
        warnedMs = now;
        warnEveryMs = twice(warnEveryMs, longestWarnMs);
        // The same text each time: the page Logging shows a repeated line once.
        log_w("VPN: no answer from %s:%u", peerName, unsigned(peerPort));
    }
}

} // namespace

bool wireguard_active() { return wg_netif != NULL; }

static time_t lastHandshake()
{
    LOCK_TCPIP_CORE();
    const time_t last = wireguardif_latest_handshake(wg_netif, wireguard_peer_index_local);
    UNLOCK_TCPIP_CORE();
    return last;
}

bool wireguard_connected()
{
    if (wg_netif == NULL)
        return false;
    const time_t last = lastHandshake();
    return last != 0 && time(nullptr) - last <= longestSilence;
}

VpnStatus wireguard_status()
{
    if (!config.vpn)
        return {VpnState::Off, -1, false};
    const uint16_t shown = shownState;
    const auto phase = static_cast<VpnPhase>(shown >> 8);
    const auto reason = static_cast<VpnReason>(shown & 0xFF);
    const bool uplink = WiFi.isConnected() || fw::network::modemUp();
    if (reason == VpnReason::BadKey || !fw::network::vpnHasTunnel(phase))
        return {fw::network::vpnState(phase, reason, uplink, false, false), -1, false};
    const time_t last = lastHandshake();
    const int32_t age = last ? static_cast<int32_t>(time(nullptr) - last) : -1;
    return {fw::network::vpnState(phase, reason, uplink, last != 0, age <= longestSilence), age, overlap};
}

void wireguard_reconnect() { reconnectAsked = true; }

bool wireguard_public_key(const char *privateKey, char (&publicKey)[45])
{
    uint8_t scalar[32], point[32];
    size_t length = sizeof(scalar), written = sizeof(publicKey);
    const bool good = wireguard_base64_decode(privateKey, scalar, &length) && length == sizeof(scalar) &&
                      crypto_scalarmult_curve25519_base(point, scalar) == 0 &&
                      wireguard_base64_encode(point, sizeof(point), publicKey, &written);
    if (!good)
        publicKey[0] = 0;
    return good;
}

namespace fw::network {

void vpnClockSet()
{
    if (!config.vpn)
        return;
    log_d("Setup Wireguard Setup!");
    renewTimer.restart(millis(), 10000);
    if (wireguard_active())
        return;
    log_d("Setup Wireguard VPN!");
    setUpAgainMs = firstSetUpMs;
    trySetUp();
}

void vpnRenewAt(uint32_t atMs)
{
    tunnel.move();
    const uint32_t now = millis();
    const int32_t left = atMs - now;
    renewTimer.restart(now, left > 0 ? left : 0);
}

void vpnReleaseModem()
{
    if (wg_netif == NULL)
        return;
    bool released = false;
    LOCK_TCPIP_CORE();
    struct netif *link;
    NETIF_FOREACH(link)
    {
        if (link->name[0] == 'p' && link->name[1] == 'p')
            released |= wireguardif_release(wg_netif, netif_get_index(link));
    }
    UNLOCK_TCPIP_CORE();
    if (!released)
        return;
    tunnel.released(millis());
    publish();
    log_i("VPN: off the modem");
    if (WiFi.isConnected()) // Else the modem asks for it when it is back.
        vpnRenewAt(millis() + 3000);
}

void vpnService()
{
    if (reconnectAsked.exchange(false) && config.vpn)
    {
        if (wg_netif != NULL)
        {
            tunnel.move();
            renewTimer.restart(millis(), 0);
        }
        else if (tunnel.waitsForSetUp())
        {
            setUpAgainMs = firstSetUpMs;
            setUpTimer.restart(millis(), 0);
        }
    }
    watchServer();
    if (tunnel.waitsForSetUp() && config.vpn && !wireguard_active() && setUpTimer.due(millis()))
        trySetUp();
    if (!renewTimer.due(millis()) || !tunnel.moves() || !config.vpn)
        return;
    renewTimer.restart(millis(), 10000);
    log_d("RENEW Device Wireguard VPN!");
    if (wg_netif != NULL)
    {
        LOCK_TCPIP_CORE();
        const err_t moved = wireguardif_changedevice(wg_netif);
        UNLOCK_TCPIP_CORE();
        if (moved != ERR_OK)
        {
            tunnel.noLink(millis());
            publish();
            log_w("VPN: no link for the tunnel, trying again");
            return; // the timer is set
        }
        askForServer(true);
    }
    tunnel.moved(millis());
    publish();
}

} // namespace fw::network
