#pragma once
#include "lwip/ip_addr.h"
struct pbuf { void *payload; u16_t tot_len, len; };
enum { PBUF_TRANSPORT, PBUF_RAM };
struct pbuf *pbuf_alloc(int layer, u16_t length, int type);
u8_t pbuf_free(struct pbuf *p);
err_t pbuf_take(struct pbuf *p, const void *data, u16_t length);
u16_t pbuf_copy_partial(const struct pbuf *p, void *to, u16_t length, u16_t offset);

#define LWIP_CHECKSUM_CTRL_PER_NETIF 0
struct netif
{
    u8_t flags, hwaddr_len, num;
    u16_t mtu;
    char name[2];
    void *state;
    ip_addr_t ip_addr, netmask, gw;
    err_t (*output)(struct netif *, struct pbuf *, const ip4_addr_t *);
    err_t (*linkoutput)(struct netif *, struct pbuf *);
};
typedef err_t (*netif_init_fn)(struct netif *);
typedef err_t (*netif_input_fn)(struct pbuf *, struct netif *);
struct netif *netif_find(const char *name);
void netif_set_link_up(struct netif *netif);
void netif_set_link_down(struct netif *netif);
