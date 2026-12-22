#include "aprs_is_session.h"
#include "igate_identity.h"
#include <assert.h>
#include <string>

using Event = AprsIsSession::Event;

static Event feed(AprsIsSession &session, const std::string &bytes, uint32_t now)
{
    Event last = Event::None;
    for (char c : bytes)
        last = session.feed(c, now);
    return last;
}

// After the login only silence tells of a connection that broke without a word.
static void testSilence(const char (&station)[10])
{
    constexpr uint32_t limit = 120000, noHeartbeat = 1800000;
    for (const uint32_t start : {5000u, UINT32_MAX - 1000, UINT32_MAX - 130000})
        for (const char *status : {"verified", "unverified"})
        {
            const auto login = [&](uint32_t now) {
                AprsIsSession session;
                session.connected(now - 20, station);
                feed(session, "# aprsc 2.1.0\r\n", now - 10);
                feed(session, std::string("# logresp ") + station + " " + status + ", server T2\r\n", now);
                assert(session.receiving());
                return session;
            };
            // Nothing but the login: there may be no heartbeat at all.
            AprsIsSession session = login(start);
            assert(!session.timedOut(start + limit) && !session.timedOut(start + noHeartbeat - 1));
            assert(session.timedOut(start + noHeartbeat));
            // Packets are no heartbeat, and keep the connection.
            uint32_t now = start + 1000;
            assert(feed(session, "W1AW>APRS:>On air\r\n", now) == Event::Packet);
            assert(!session.timedOut(now + noHeartbeat - 1) && session.timedOut(now + noHeartbeat));

            // One comment line may be a greeting, also with packets before and after it, and
            // so may several at once.
            for (int i = 0; i < 2; ++i)
            {
                now += 500 * i;
                assert(feed(session, "# Welcome\r\n", now) == Event::Comment);
                assert(!session.timedOut(now + noHeartbeat - 1) && session.timedOut(now + noHeartbeat));
            }
            now += 20000;
            assert(feed(session, "W1AW>APRS:>On air\r\n", now) == Event::Packet);
            assert(!session.timedOut(now + noHeartbeat - 1));

            assert(feed(session, "# aprsc 2.1.0 heartbeat\r\n", now) == Event::Comment);
            assert(!session.timedOut(now + limit - 1) && session.timedOut(now + limit));
            // Every line counts from here, a packet and one that is too long as well.
            now += limit - 1;
            assert(feed(session, "W1AW>APRS:>On air\r\n", now) == Event::Packet);
            assert(!session.timedOut(now + limit - 1));
            now += limit - 1;
            assert(feed(session, std::string(600, 'A') + "\r\n", now) == Event::None);
            assert(!session.timedOut(now + limit - 1));
            // A line that never ends does not.
            assert(feed(session, "W1AW>APRS:>On", now + 1000) == Event::None);
            assert(session.timedOut(now + limit));
            // The next connection starts without a heartbeat.
            session.failed(now + limit);
            assert(!session.timedOut(now + limit + noHeartbeat) && session.canConnect(now + limit + 5000));
            session.connected(now, station);
            feed(session, "# aprsc 2.1.0\r\n", now);
            feed(session, std::string("# logresp ") + station + " " + status + ", server T2\r\n", now);
            assert(session.receiving() && !session.timedOut(now + limit));

            // A server that says something every five minutes keeps its connection.
            session = login(start);
            now = start;
            for (int i = 0; i < 10; ++i)
            {
                now += 300000;
                assert(!session.timedOut(now) && feed(session, "# still here\r\n", now) == Event::Comment);
                // Packets in between do not make a heartbeat of them.
                assert(feed(session, "W1AW>APRS:>On air\r\n", now + 290000) == Event::Packet);
            }
        }
}

int main()
{
    AprsIsSession session;
    char station[10] = {};
    char login[128];
    assert(formatIgateCall(station, "W1AW", 0) && !strcmp(station, "W1AW"));
    assert(formatIgateCall(station, "HS5TQA", 15) && !strcmp(station, "HS5TQA-15"));
    assert(!formatIgateCall(station, "W1", 1));
    assert(!formatIgateCall(station, "W1AW", 16));
    assert(!formatIgateCall(station, "ABCDEFG", 10));
    assert(!formatIgateCall(station, "ABCDEF12", 0));

    const uint32_t start = UINT32_MAX - 3000;
    assert(session.canConnect(start));
    session.connected(start, station);
    assert(!session.verified() && !session.receiving());
    assert(!session.login(login, 1234, "test", ""));
    assert(!session.timedOut(start + 9999));
    assert(session.timedOut(start + 10000));
    session.failed(start);
    assert(!session.canConnect(start + 4999));
    assert(session.canConnect(start + 5000));
    session.connected(start + 5000, station);

    assert(feed(session, "# aprsc 2.", start + 5001) == Event::None);
    assert(feed(session, "1.0\r", start + 5002) == Event::None);
    assert(feed(session, "\n", start + 5003) == Event::Login);
    assert(!session.verified() && !session.receiving());
    assert(!session.timedOut(start + 15002));
    assert(session.timedOut(start + 15003));
    assert(session.login(login, 1234, "test", "m/10"));
    assert(!strcmp(login, "user HS5TQA-15 pass 1234 vers ESP32APRS_LoRa Vtest filter m/10\r\n"));
    assert(session.login(login, 1234, "test", ""));
    assert(!strcmp(login, "user HS5TQA-15 pass 1234 vers ESP32APRS_LoRa Vtest\r\n"));
    assert(feed(session, "# server heartbeat\r\n", 3000) == Event::Comment);
    assert(feed(session, "W1AW>APRS:>On air\r\n", 3000) == Event::None);
    assert(feed(session, "# logresp HS5TQA-1 verified, server T2\r\n", 3000) == Event::Comment);
    assert(!session.verified());
    assert(feed(session, "# logresp hs5tqa-15 unver", 3000) == Event::None);
    assert(feed(session, "ified, server T2\r\n", 3001) == Event::ReadOnly);
    assert(!session.verified() && session.receiving());
    assert(feed(session, "W1AW>APRS:>On air\r\n", 3100) == Event::Packet);
    assert(!strcmp(session.data(), "W1AW>APRS:>On air"));
    assert(!session.timedOut(20000));
    assert(feed(session, "partial", 3100) == Event::None);
    session.failed(3200);
    assert(!session.verified() && !session.receiving());
    session.connected(8200, station);
    assert(feed(session, "# aprsc 2.1.0\r\n", 8200) == Event::Login);
    assert(feed(session, "# logresp HS5TQA-15 verified, server T2, filter m/10\r\n", 8201) == Event::Verified);
    assert(session.verified() && session.receiving());
    assert(session.matches("hs5tqa-15") && !session.matches("HS5TQA-9"));
    assert(feed(session, std::string(510, 'A') + "\r\n", 8300) == Event::Packet);
    assert(strlen(session.data()) == 510);
    assert(feed(session, std::string(511, 'A') + "\r\n", 8300) == Event::None);
    assert(feed(session, "W1AW>APRS:>Next packet\r\n", 8300) == Event::Packet);
    assert(!strcmp(session.data(), "W1AW>APRS:>Next packet"));

    uint32_t now = UINT32_MAX - 10;
    for (uint32_t wait : {5000, 10000, 20000, 40000, 60000, 60000})
    {
        session.failed(now);
        assert(!session.verified() && !session.receiving());
        assert(!session.canConnect(now + wait - 1));
        now += wait;
        assert(session.canConnect(now));
    }
    testSilence(station);
    puts("APRS-IS session tests passed");
}
