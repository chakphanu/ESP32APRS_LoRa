#pragma once
#include <cstddef>
#include <cstdint>
#include <arpa/inet.h>
#include <sys/time.h>
#include <unistd.h>

using err_t = int;
using mem_size_t = size_t;
enum { ERR_OK, ERR_MEM = -1, ERR_VAL = -6, IP_PROTO_ICMP = 1, ICMP_ECHO = 8 };
struct icmp_echo_hdr { uint8_t type, code; uint16_t chksum, id, seqno; };
struct ip_hdr { uint8_t v_hl; uint8_t rest[19]; };
struct ip4_addr_t { uint32_t addr; };
#define IPH_HL(header) ((header)->v_hl & 0x0f)
#define ICMPH_TYPE_SET(header, value) ((header)->type = (value))
#define ICMPH_CODE_SET(header, value) ((header)->code = (value))
#define inet_addr_from_ip4addr(to, from) ((to)->s_addr = (from)->addr)
#define inet_addr_to_ip4addr(to, from) ((to)->addr = (from)->s_addr)
#undef inet_ntoa
inline const char *inet_ntoa(const ip4_addr_t &) { return "192.0.2.1"; }
inline uint16_t inet_chksum(const void *, uint16_t) { return 0; }
// The structure of lwIP has a length, that of this computer has none.
struct lwip_sockaddr_in { uint8_t sin_len, sin_family; uint16_t sin_port; in_addr sin_addr; char sin_zero[8]; };
#define sockaddr_in lwip_sockaddr_in
struct hostent { int h_length; char **h_addr_list; };
inline hostent *gethostbyname(const char *) { return nullptr; }

void *mem_malloc(mem_size_t size);
void mem_free(void *memory);
int testSocket();
int testSend(const void *data, size_t size);
int testReceive(void *data, size_t size, const socklen_t *addressSize);
void testClose();
#define socket(...) testSocket()
#define setsockopt(...) 0
#define sendto(s, data, size, ...) testSend(data, size)
#define recvfrom(s, data, size, flags, from, length) testReceive(data, size, length)
#define closesocket(s) testClose()
#define close(s) testClose()
