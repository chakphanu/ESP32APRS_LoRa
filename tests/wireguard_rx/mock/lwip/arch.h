#pragma once
#include <stdint.h>
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef uint32_t u32_t;
typedef int8_t err_t;
enum { ERR_OK = 0, ERR_MEM = -1, ERR_BUF = -2, ERR_RTE = -4, ERR_CONN = -11, ERR_IF = -12, ERR_ARG = -16 };
#define LWIP_IPV4 1
#define LWIP_IPV6 0
#define LWIP_ASSERT(message, ok) ((void)(ok))
#define PP_NTOHS(x) __builtin_bswap16(x)
#define PP_NTOHL(x) __builtin_bswap32(x)
