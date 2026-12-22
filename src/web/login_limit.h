#pragma once

#include <cstddef>
#include <cstdint>

namespace fw::web {

// Slows down a client that guesses the password. After five wrong ones it has to wait,
// first 2 s and at last a minute, and may then try once more. Nobody is shut out for good.
//
// Each address counts for itself, so strangers do not keep the owner out. The table is
// small, and a new address takes the place of the one that was wrong the longest ago. Who has
// more addresses than places can guess faster, but this shuts nobody out. A login that worked
// goes on even while others try from the same address, for example behind one router.
//
// Without lock and clock: one task asks, and brings the time in milliseconds.
class LoginLimit
{
public:
    static constexpr uint8_t freeTries = 5;
    static constexpr uint32_t longestWait = 60000, forgetAfter = 600000;

    // How long this client has to wait before its password is looked at. login is a
    // number for one login of a browser, see login.cpp.
    uint32_t wait(uint32_t address, uint32_t login, uint32_t now) const
    {
        for (const Login &known : logins_)
            if (known.used && known.address == address && known.login == login)
                return 0;
        const Client *client = find(address, now);
        const uint32_t pause = client ? pauseAfter(client->wrong) : 0;
        const uint32_t past = client ? now - client->last : 0;
        return past < pause ? pause - past : 0;
    }

    void wrong(uint32_t address, uint32_t login, uint32_t now)
    {
        for (Login &known : logins_)
            if (known.address == address && known.login == login)
                known = {};
        Client *client = const_cast<Client *>(find(address, now));
        if (!client)
        {
            client = &clients_[0];
            for (Client &other : clients_)
                if (counts(*client, now) && (!counts(other, now) || now - other.last > now - client->last))
                    client = &other;
            client->wrong = 0;
        }
        client->address = address;
        client->last = now;
        if (client->wrong < 100)
            ++client->wrong;
    }

    void right(uint32_t address, uint32_t login, uint32_t now)
    {
        Login *place = &logins_[0];
        for (Login &known : logins_)
        {
            if (known.used && known.address == address && known.login == login)
            {
                known.last = now;
                return;
            }
            if (place->used && (!known.used || now - known.last > now - place->last))
                place = &known;
        }
        *place = {address, login, now, true};
        // Only a new login ends the wait. The requests of an old one would end it for a
        // stranger at the same address too.
        for (Client &client : clients_)
            if (client.address == address)
                client = {};
    }

    static constexpr size_t places = 32;

private:
    struct Client
    {
        uint32_t address, last;
        uint8_t wrong;
    };
    struct Login
    {
        uint32_t address, login, last;
        bool used;
    };

    static uint32_t pauseAfter(uint8_t wrong)
    {
        if (wrong < freeTries)
            return 0;
        const unsigned doubled = wrong - freeTries;
        return doubled < 5 ? 2000u << doubled : longestWait;
    }
    static bool counts(const Client &client, uint32_t now) { return client.wrong && now - client.last < forgetAfter; }

    const Client *find(uint32_t address, uint32_t now) const
    {
        for (const Client &client : clients_)
            if (counts(client, now) && client.address == address)
                return &client;
        return nullptr;
    }

    Client clients_[places] = {};
    Login logins_[4] = {};
};

} // namespace fw::web
