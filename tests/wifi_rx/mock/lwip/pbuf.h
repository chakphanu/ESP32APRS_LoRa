#pragma once
#include <cstddef>
#include <cstdint>

enum pbuf_layer { PBUF_RAW = 0 };
enum pbuf_type { PBUF_RAM = 1, PBUF_REF = 2 };
using err_t = signed char;
struct pbuf
{
    void *payload;
    uint16_t tot_len;
};

extern "C" pbuf *pbuf_alloc(pbuf_layer, uint16_t, pbuf_type);
extern "C" err_t pbuf_take(pbuf *, const void *, uint16_t);
