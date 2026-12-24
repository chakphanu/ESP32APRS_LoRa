#pragma once
struct esp_netif_obj
{
    int freed;
    void *last;
};
using esp_netif_t = esp_netif_obj;
