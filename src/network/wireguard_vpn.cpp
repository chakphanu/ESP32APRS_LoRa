// The WireGuard tunnel. Built only with the feature, see include/wireguard_vpn.h.
#include "wireguard_vpn.h"
#include "main.h"
#include "millis_timer.h"
#include "network/modem.h"
#include <Arduino.h>
#include <WiFi.h>
#include <cstdio>
#include <ctime>
#include <lwip/tcpip.h>

extern "C" {
#include "wireguardif.h"
#include "wireguard.h"
#include "wireguard-platform.h"
}

namespace {

struct netif wg_netif_struct = {};
struct netif *wg_netif = NULL;
uint8_t wireguard_peer_index_local = WIREGUARDIF_INVALID_INDEX;
MillisTimer renewTimer;
bool connected = false; // The tunnel follows the present uplink.

// What the log tells about the server. The names are those of the setup.
char peerName[sizeof(config.wg_peer_address)];
uint16_t peerPort;
uint32_t lookedMs, warnedMs;
constexpr uint32_t firstWarnMs = 60000, longestWarnMs = 600000;
uint32_t warnEveryMs = firstWarnMs; // Doubles with each warning.
bool answered = false;

// The tunnel waits for an uplink and the address of its server.
bool setUpWaits = false;
MillisTimer setUpTimer;
uint32_t setUpAgainMs = firstWarnMs; // Doubles with each failure.

void setUp(const IPAddress &hostIp)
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
    // Setup the WireGuard device structure
    wg.private_key = config.wg_private_key;
    wg.listen_port = config.wg_port+1;
    wg.bind_netif = NULL; // NB! not working on ESP32 even if set!

    if(wg_netif==NULL){
        // The random numbers of the keys. Without this mbedTLS calls an entropy source that is not there.
        if (wireguard_platform_init() != ESP_OK)
        {
            log_e("VPN: no random numbers");
            return;
        }
        // Register the new WireGuard network interface with lwIP
        LOCK_TCPIP_CORE();
        wg_netif = netif_add(&wg_netif_struct, ip_2_ip4(&ipaddr), ip_2_ip4(&netmask), ip_2_ip4(&gateway), &wg, &wireguardif_init, &ip_input);
        // Mark the interface as administratively up, link up flag is set automatically when peer connects
        if (wg_netif != NULL)
            netif_set_up(wg_netif);
        UNLOCK_TCPIP_CORE();
        if (wg_netif == NULL)
        {
            log_e("VPN: no tunnel, check the private key");
            return;
        }
    }

    // Initialise the first WireGuard peer structure
    wireguardif_peer_init(&peer);
    peer.public_key = config.wg_public_key;
    peer.preshared_key = NULL;
    // Allow all IPs through tunnel
    IP_ADDR4(&peer.allowed_ip, 0, 0, 0, 0);
    IP_ADDR4(&peer.allowed_mask, 0, 0, 0, 0);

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
    lookedMs = warnedMs = millis();
    warnEveryMs = firstWarnMs;
    answered = false;
}

uint32_t twice(uint32_t waitMs) { return waitMs < longestWarnMs / 2 ? waitMs * 2 : longestWarnMs; }

void trySetUp()
{
    IPAddress server;
    const bool uplink = WiFi.isConnected() || fw::network::modemUp();
    setUpWaits = !uplink || !WiFi.hostByName(config.wg_peer_address, server);
    if (!setUpWaits)
    {
        setUp(server);
        connected = true;
        return;
    }
    if (uplink)
        log_w("VPN: no address found for %s", config.wg_peer_address);
    setUpTimer.restart(millis(), setUpAgainMs);
    setUpAgainMs = twice(setUpAgainMs);
}

// Tells in the log whether the server answers, looked at every 5 s.
void watchServer()
{
    const uint32_t now = millis();
    if (!config.vpn || wg_netif == NULL || now - lookedMs < 5000)
        return;
    lookedMs = now;
    const bool answers = wireguard_connected();
    if (answers != answered)
    {
        answered = answers;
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
        warnEveryMs = twice(warnEveryMs);
        // The same text each time: the page Logging shows a repeated line once.
        log_w("VPN: no answer from %s:%u", peerName, unsigned(peerPort));
    }
}

} // namespace

bool wireguard_active() { return wg_netif != NULL; }

bool wireguard_connected()
{
    // WireGuard makes new keys every 180 s and asks for them again every 5 s.
    constexpr time_t longest = 210;
    if (wg_netif == NULL)
        return false;
    LOCK_TCPIP_CORE();
    const time_t last = wireguardif_latest_handshake(wg_netif, wireguard_peer_index_local);
    UNLOCK_TCPIP_CORE();
    return last != 0 && time(nullptr) - last <= longest;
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
    setUpAgainMs = firstWarnMs;
    trySetUp();
}

void vpnRenewAt(uint32_t atMs)
{
    connected = false;
    const uint32_t now = millis();
    const int32_t left = atMs - now;
    renewTimer.restart(now, left > 0 ? left : 0);
}

void vpnService()
{
    watchServer();
    if (setUpWaits && config.vpn && !wireguard_active() && setUpTimer.due(millis()))
        trySetUp();
    if (!renewTimer.due(millis()) || connected || !config.vpn)
        return;
    renewTimer.restart(millis(), 10000);
    log_d("RENEW Device Wireguard VPN!");
    if (wg_netif != NULL)
    {
        LOCK_TCPIP_CORE();
        wireguardif_changedevice(wg_netif);
        UNLOCK_TCPIP_CORE();
    }
    connected = true;
}

} // namespace fw::network
