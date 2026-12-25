// Gives lwIP the name servers of the link that carries the traffic.
#include "name_servers.h"

#include <Arduino.h>
#include <lwip/dns.h>
#include <lwip/tcpip.h>

namespace fw::network {

static NameServers servers; // Of the event task alone.

void learnNameServers(Route link)
{
    NameServers::List now;
    LOCK_TCPIP_CORE();
    for (size_t i = 0; i < NameServers::count; ++i)
    {
        const ip_addr_t *server = dns_getserver(i);
        now.address[i] = IP_IS_V4(server) ? ip_2_ip4(server)->addr : 0;
    }
    UNLOCK_TCPIP_CORE();
    servers.learn(link, now);
}

void useNameServers(Route link)
{
    const NameServers::List &list = servers.of(link);
    if (list.empty())
        return;
    LOCK_TCPIP_CORE();
    for (size_t i = 0; i < NameServers::count; ++i)
    {
        ip_addr_t server = {};
        ip_addr_set_ip4_u32(&server, list.address[i]);
        dns_setserver(i, &server);
    }
    UNLOCK_TCPIP_CORE();
    log_i("Name servers of the %s in use", link == Route::Station ? "WiFi" : "modem");
}

} // namespace fw::network
