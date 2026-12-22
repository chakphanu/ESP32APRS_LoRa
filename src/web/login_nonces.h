#pragma once

#include <cstddef>
#include <cstdint>

namespace fw::web {

// The nonces that this device gave out for a login by Digest. Each one is worth something for
// a limited time, and each request with it once: the browser counts its requests in nc, so a
// header that somebody has overheard opens nothing. LOG OUT takes the nonces of an address away.
//
// A browser that comes with an old nonce and the right password gets a new one and goes on
// without a question. So a small table is enough, and nothing is kept over a restart.
//
// Without lock and clock: one task asks, and brings the time in milliseconds.
class LoginNonces
{
public:
    static constexpr uint32_t lifetime = 3600000;

    // AfterLogout is the first request with a nonce that was given with logout.
    enum class Use : uint8_t { Refused, Good, AfterLogout };

    // id is random and not 0.
    void give(uint64_t id, uint32_t now, bool logout = false)
    {
        given_[next_] = {id, 0, now, now, 0, 0, logout};
        next_ = (next_ + 1) % (sizeof(given_) / sizeof(given_[0]));
    }

    // Only after the password was found right. count is the nc of the request.
    Use use(uint64_t id, uint32_t count, uint32_t address, uint32_t now)
    {
        if (!id || !count)
            return Use::Refused;
        for (Nonce &login : logins_)
            if (login.id == id)
            {
                if (now - login.given >= lifetime)
                    login = {};
                if (!login.id || !counts(login, count))
                    return Use::Refused;
                login.last = now;
                login.address = address;
                return Use::Good;
            }
        for (Nonce &fresh : given_)
            if (fresh.id == id)
            {
                const Nonce nonce = fresh;
                fresh = {};
                if (now - nonce.given >= lifetime)
                    return Use::Refused;
                placeFor(now) = {id, 1, nonce.given, now, count, address, false};
                return nonce.logout ? Use::AfterLogout : Use::Good;
            }
        return Use::Refused;
    }

    void remove(uint32_t address)
    {
        for (Nonce &login : logins_)
            if (login.address == address)
                login = {};
    }

private:
    struct Nonce
    {
        uint64_t id, seen; // seen: a bit for each of the last 64 counts, the highest one is bit 0
        uint32_t given, last, highest, address;
        bool logout;
    };

    // The requests of a page overtake each other, so a count may be lower than the last one.
    static bool counts(Nonce &login, uint32_t count)
    {
        if (count > login.highest)
        {
            const uint32_t steps = count - login.highest;
            login.seen = (steps < 64 ? login.seen << steps : 0) | 1;
            login.highest = count;
            return true;
        }
        const uint32_t back = login.highest - count;
        if (back >= 64 || (login.seen >> back & 1))
            return false;
        login.seen |= uint64_t(1) << back;
        return true;
    }

    // A free place, or that of the login unused for the longest time.
    Nonce &placeFor(uint32_t now)
    {
        Nonce *place = &logins_[0];
        for (Nonce &login : logins_)
            if (place->id && (!login.id || now - login.last > now - place->last))
                place = &login;
        return *place;
    }

    // Everybody can ask for a nonce, but only the password gets one into the second list.
    Nonce given_[16] = {}, logins_[8] = {};
    uint8_t next_ = 0;
};

} // namespace fw::web
