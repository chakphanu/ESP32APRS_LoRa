#pragma once
#include <cstdint>
struct ip4_addr_t { uint32_t addr; };
struct ip_addr_t : ip4_addr_t { bool v4 = true; };
#define IP_IS_V4(address) ((address)->v4)
#define ip_2_ip4(address) (static_cast<const ip4_addr_t *>(address))
#define ip_addr_set_ip4_u32(address, value) ((address)->addr = (value), (address)->v4 = true)
const ip_addr_t *dns_getserver(uint8_t);
void dns_setserver(uint8_t, const ip_addr_t *);
