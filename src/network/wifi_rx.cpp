// The prebuilt lwIP of Arduino keeps received WiFi data in the buffers of the driver
// and gives each one back through its interface when the data is read. WiFi.mode(WIFI_OFF)
// deletes the interface, so a socket that still held unread data then called into freed
// memory at its next read or close. tools/wifi_rx.py links the interface to this function,
// which copies the data and returns the buffer at once, as CONFIG_LWIP_L2_TO_L3_COPY does
// in a build of ESP-IDF. No socket, whoever owns it, depends on the interface after that.
#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <lwip/pbuf.h>

// Null leaves the buffer to the caller, which returns it and drops the data.
extern "C" struct pbuf *__wrap_esp_pbuf_allocate(esp_netif_t *netif, void *data, size_t length, void *buffer)
{
    if (length > UINT16_MAX)
        return nullptr;
    struct pbuf *copy = pbuf_alloc(PBUF_RAW, static_cast<uint16_t>(length), PBUF_RAM);
    if (!copy)
        return nullptr;
    pbuf_take(copy, data, static_cast<uint16_t>(length));
    esp_netif_free_rx_buffer(netif, buffer);
    return copy;
}
