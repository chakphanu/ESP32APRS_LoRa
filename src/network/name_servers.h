#pragma once

// lwIP has one list of name servers for all links, and the link that comes up last writes
// it. The servers of a mobile network answer only over the modem, but the station carries
// the traffic while both are up. So each link keeps its own servers here.

#include <stddef.h>
#include <stdint.h>
#include "uplink_policy.h"

namespace fw::network {

// Without I/O. Addresses are IPv4 in network order, 0 is none.
class NameServers
{
public:
    static constexpr size_t count = 2;
    struct List
    {
        uint32_t address[count] = {};
        bool empty() const { return !address[0]; }
    };

    // The list of lwIP just after `link` got its address. It can still hold a server of the
    // other link, which stays there when this link has brought only one.
    void learn(Route link, const List &now)
    {
        List own;
        size_t used = 0;
        // Two networks can legitimately supply the same primary server.
        // Only a secondary slot can still belong to the previous link.
        const auto &other = of(link == Route::Station ? Route::Modem : Route::Station);
        for (size_t i = 0; i < count; ++i)
        {
            const uint32_t server = now.address[i];
            if (server && (i == 0 || !has(other, server)))
                own.address[used++] = server;
        }
        if (used)
            (link == Route::Station ? station_ : modem_) = own;
    }
    // Empty: nothing is known, leave the list of lwIP alone.
    const List &of(Route link) const { return link == Route::Station ? station_ : modem_; }

private:
    static bool has(const List &list, uint32_t server)
    {
        for (const uint32_t known : list.address)
            if (known == server)
                return true;
        return false;
    }
    List station_, modem_;
};

// In the event task only. Without a modem there is one link, and lwIP keeps its servers.
#ifdef PPPOS
void learnNameServers(Route link); // The link has just got its address.
void useNameServers(Route link);   // This link carries the traffic now.
#else
inline void learnNameServers(Route) {}
inline void useNameServers(Route) {}
#endif

} // namespace fw::network
