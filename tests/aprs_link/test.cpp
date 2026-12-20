#include "link.h"
#include <Arduino.h>
#include "parse_aprs.h"

Settings config;
uint32_t now;
ParseAPRS aprsParse;
std::string input, output;
bool busy;
bool online = false, accept = false, shortWrite = false;
int attempts;
size_t budget = SIZE_MAX;
int deleted;

using fw::network::AprsIsLink;
AprsIsLink fw::network::aprsClient;

// NetworkClient::write returns a byte count. Check every possible count
// across the two calls (payload, CRLF), including a complete write.
static void checkWriteCounts()
{
    using Event = AprsIsSession::Event;
    const std::string login = "user HS5TQA-10 pass 123 vers ESP32APRS_LoRa V1.0x filter r/12/101/25\r\n";
    char raw[300]{};
    shortWrite = false;
    for (size_t n = 0; n < login.size(); ++n)
    {
        AprsIsLink link;
        output.clear();
        budget = n;
        link.poll(raw);
        input = "# aprsc 2.1\r\n";
        link.poll(raw);
        assert(output == login.substr(0, n));
        assert(!online && !link.receiving() && !link.writeLine("next"));
    }
    unsigned cases = 0;
    for (size_t len = 1; len <= 510; ++len)
    {
        const std::string payload(len, 'A');
        const std::string expected = payload + "\r\n";
        for (size_t n = 0; n <= expected.size(); ++n)
        {
            AprsIsLink link;
            budget = login.size();
            output.clear();
            link.poll(raw);
            input = "# aprsc 2.1\r\n";
            link.poll(raw);
            assert(output == login && !link.connected());
            input = "# logresp HS5TQA-10 verified, server T2TEST\r\n";
            assert(link.poll(raw) == Event::Verified);
            budget = n;
            output.clear();
            const bool complete = n == expected.size();
            assert(link.writeLine(payload.c_str(), len) == complete);
            assert(output == expected.substr(0, n));
            assert(link.connected() == complete);
            if (!complete)
            {
                budget = SIZE_MAX;
                assert(!link.writeLine("next") && output == expected.substr(0, n));
                link.poll(raw);
                assert(!online);
            }
            ++cases;
        }
    }
    printf("Exact byte counts passed: %zu incomplete logins, %u payload/CRLF cases\n",
           login.size(), cases);
}

int main()
{
    using Event = AprsIsSession::Event;
    char raw[300]{};
    AprsIsLink link;
    now = UINT32_MAX - 1000;
    link.poll(raw);
    assert(attempts == 1 && !link.connected() && output.empty());
    accept = true;
    now += 4999;
    link.poll(raw);
    assert(attempts == 1);
    ++now;
    link.poll(raw);
    assert(attempts == 2 && !link.connected());
    input = "# aprsc 2.";
    link.poll(raw);
    assert(output.empty());
    input = "1.0\r\n";
    link.poll(raw);
    assert(output == "user HS5TQA-10 pass 123 vers ESP32APRS_LoRa V1.0x filter r/12/101/25\r\n");
    output.clear();
    assert(!link.writeLine("W1AW>APRS:>test"));
    input = "# logresp HS5TQA-10 verified, server T2TEST\r\n";
    assert(link.poll(raw) == Event::Verified && link.connected());
    assert(link.writeLine("line trailing data", 4) && output == "line\r\n");
    input = "W1AW>APRS:>hello\r";
    assert(link.poll(raw) == Event::None);
    input = "\n";
    assert(link.poll(raw) == Event::Packet && !strcmp(raw,"W1AW>APRS:>hello"));
    input = "W1AW>APRS:>" + std::string(300, 'a') + "\r\nW1AW>APRS:>next\r\n";
    assert(link.poll(raw) != Event::Packet);
    assert(link.poll(raw) == Event::Packet && !strcmp(raw, "W1AW>APRS:>next"));
    shortWrite = true;
    output.clear();
    assert(!link.writeLine("line") && !link.connected() && output == "lin");
    link.poll(raw);
    assert(!online);
    now += 5000;
    shortWrite = false;
    link.poll(raw);
    assert(online);
    input = "# aprsc 2.1\r\n";
    link.poll(raw);
    input = "# logresp HS5TQA-10 unverified, server T2TEST\r\n";
    assert(link.poll(raw) == Event::ReadOnly);
    assert(link.receiving() && !link.connected() && !link.writeLine("offline"));
    TaskHandle_t network = &attempts;
    busy = true;
    assert(!link.stopNetworkTask(network) && network && !deleted);
    assert(!link.receiving());
    busy = false;
    assert(link.stopNetworkTask(network) && !network && deleted == 1);
    assert(!online && !link.connected());
    link.poll(raw);
    now += 60000;
    link.poll(raw);
    assert(online);
    shortWrite = true;
    input = "# aprsc 2.1\r\n";
    link.poll(raw);
    assert(!online && !link.connected());
    checkWriteCounts();
    puts("Read-only login, Mode B busy/deferred deletion, wake and short login passed");
    puts("Offline TCP link passed: retry, split banner, login, gate, split RX, long line, short write");
}
