#pragma once
#include <cstdint>
struct Configuration
{
    bool vpn = true;
    char wg_local_address[16] = "10.0.0.2", wg_netmask_address[16] = "255.255.255.0", wg_gw_address[16] = "10.0.0.1";
    char wg_peer_address[16] = "192.0.2.1", wg_private_key[45] = "private", wg_public_key[45] = "public";
    uint16_t wg_port = 51820;
    char wg_preshared_key[45] = "", wg_allowed_ips[19] = "";
    uint16_t wg_keepalive = 0, wg_mtu = 0;
};
extern Configuration config;
