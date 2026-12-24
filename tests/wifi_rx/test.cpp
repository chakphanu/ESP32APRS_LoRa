#include <cassert>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <lwip/pbuf.h>

extern "C" pbuf *__wrap_esp_pbuf_allocate(esp_netif_t *, void *, size_t, void *);

namespace
{
bool full;
int allocated;
}

extern "C" pbuf *pbuf_alloc(pbuf_layer layer, uint16_t length, pbuf_type type)
{
    assert(layer == PBUF_RAW && type == PBUF_RAM);
    if (full)
        return nullptr;
    ++allocated;
    pbuf *p = static_cast<pbuf *>(malloc(sizeof(pbuf) + length));
    *p = {p + 1, length};
    return p;
}

extern "C" err_t pbuf_take(pbuf *p, const void *data, uint16_t length)
{
    assert(length <= p->tot_len);
    memcpy(p->payload, data, length);
    return 0;
}

extern "C" void esp_netif_free_rx_buffer(void *netif, void *buffer)
{
    auto *n = static_cast<esp_netif_t *>(netif);
    ++n->freed;
    n->last = buffer;
    memset(buffer, 0xEE, 1514); // The driver uses it for the next frame.
}

int main()
{
    static unsigned char driver[1514], sent[1514];
    for (size_t length : {size_t{1}, size_t{60}, size_t{1514}})
    {
        for (size_t i = 0; i < sizeof(sent); ++i)
            sent[i] = driver[i] = static_cast<unsigned char>(i * 7 + length);
        auto *netif = new esp_netif_t{};
        pbuf *p = __wrap_esp_pbuf_allocate(netif, driver, length, driver);
        assert(p && p->tot_len == length && p->payload != driver);
        assert(netif->freed == 1 && netif->last == driver); // At once, not when the data is read.
        delete netif;                                       // WiFi goes off with the data still unread.
        assert(!memcmp(p->payload, sent, length));
        free(p);
    }

    // Without memory the caller gives the buffer back: twice would free a buffer in use.
    esp_netif_t netif{};
    full = true;
    assert(!__wrap_esp_pbuf_allocate(&netif, driver, 60, driver) && !netif.freed);
    // A length that does not fit a pbuf is refused, not cut.
    full = false;
    allocated = 0;
    assert(!__wrap_esp_pbuf_allocate(&netif, driver, 65536 + 60, driver) && !netif.freed && !allocated);
}
