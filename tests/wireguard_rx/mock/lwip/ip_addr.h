// IPv4 only, as a build without IPv6 has it.
#pragma once
#include "lwip/arch.h"
typedef struct { u32_t addr; } ip4_addr_t;
typedef ip4_addr_t ip_addr_t;
static const ip_addr_t ip_addr_any = {0};
#define IP_ADDR_ANY (&ip_addr_any)
#define ip_2_ip4(a) (a)
#define ip4_addr_get_u32(a) ((a)->addr)
#define ip_addr_cmp(a, b) ((a)->addr == (b)->addr)
#define ip_addr_copy(to, from) ((to).addr = (from).addr)
#define ip_addr_copy_from_ip4(to, from) ((to).addr = (from).addr)
#define ip_addr_isany(a) ((a)->addr == 0)
#define ip_addr_netcmp(a, b, mask) ((((a)->addr ^ (b)->addr) & (mask)->addr) == 0)
#define ip_addr_set_any(v6, a) ((a)->addr = 0)
#define IP_IS_V4(a) 1
