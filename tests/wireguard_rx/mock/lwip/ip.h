#pragma once
#include "lwip/netif.h"
struct ip_hdr
{
    u8_t v_hl, tos;
    u16_t len, id, offset;
    u8_t ttl, proto;
    u16_t chksum;
    ip4_addr_t src, dest;
};
#define IPH_V(h) ((h)->v_hl >> 4)
#define IPH_LEN(h) ((h)->len)
err_t ip_input(struct pbuf *p, struct netif *netif);
