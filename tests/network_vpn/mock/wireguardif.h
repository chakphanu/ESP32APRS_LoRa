#pragma once
#include "lwip/tcpip.h"
#include <ctime>
#define WIREGUARDIF_INVALID_INDEX (0xFF)
#define WIREGUARDIF_MTU (1420)
struct wireguardif_init_data
{
    const char *private_key;
    uint16_t listen_port;
    netif *bind_netif;
};
struct wireguardif_peer
{
    const char *public_key;
    const uint8_t *preshared_key;
    ip_addr_t allowed_ip, allowed_mask, endpoint_ip;
    uint16_t endport_port, keep_alive;
};
err_t wireguardif_init(netif *);
void wireguardif_peer_init(wireguardif_peer *);
err_t wireguardif_add_peer(netif *, wireguardif_peer *, uint8_t *index);
err_t wireguardif_connect(netif *, uint8_t index);
err_t wireguardif_changedevice(netif *);
bool wireguardif_release(netif *, uint8_t link_index);
err_t wireguardif_update_endpoint(netif *, uint8_t index, const ip_addr_t *, uint16_t port);
time_t wireguardif_latest_handshake(netif *, uint8_t index);
