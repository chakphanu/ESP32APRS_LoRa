#pragma once
#include <cstdint>
struct ip4_addr_t { uint32_t addr; };
struct ip_addr_t { ip4_addr_t v4; };
struct netif { void *state; uint16_t mtu; char name[2]; uint8_t num; netif *next; };
extern netif *netif_list;
#define NETIF_FOREACH(n) for ((n) = netif_list; (n) != nullptr; (n) = (n)->next)
inline uint8_t netif_get_index(const netif *n) { return n->num + 1; }
using err_t = int;
inline constexpr err_t ERR_OK = 0;
using netif_init_fn = err_t (*)(netif *);
using netif_input_fn = err_t (*)(void *, netif *);
extern bool coreLocked;
#define LOCK_TCPIP_CORE() (coreLocked = true)
#define UNLOCK_TCPIP_CORE() (coreLocked = false)
#define ip_2_ip4(address) (&(address)->v4)
#define ip_addr_isany(address) ((address)->v4.addr == 0)
#define ip_addr_set(to, from) (*(to) = *(from))
#define IP_ADDR4(address, a, b, c, d) ((address)->v4.addr = (a) | (b) << 8 | (c) << 16 | (d) << 24)
extern "C" {
int ipaddr_aton(const char *text, ip_addr_t *address);
err_t ip_input(void *, netif *);
netif *netif_add(netif *, const ip4_addr_t *, const ip4_addr_t *, const ip4_addr_t *, void *state,
                 netif_init_fn, netif_input_fn);
void netif_set_up(netif *);
}
