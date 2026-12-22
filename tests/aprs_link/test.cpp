#include "link.h"
#include <Arduino.h>
#include <chrono>
#include <fcntl.h>
#include <functional>
#include <unistd.h>
#include "parse_aprs.h"

Settings config;
uint32_t now;
ParseAPRS aprsParse;
std::string input, output, server;
bool busy;
bool online = false, accept = false, shortWrite = false;
int attempts, socketFd;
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

// The settings are read again for each connection, and a change ends the present one.
static void checkChangedSettings()
{
    using Event = AprsIsSession::Event;
    const Settings before = config;
    char raw[300]{};
    AprsIsLink link;
    const auto login = [&] {
        output.clear();
        now += 60000;
        link.poll(raw);
        input = "# aprsc 2.1\r\n";
        link.poll(raw);
        input = "# logresp " + std::string(config.igate_mycall) + "-" + std::to_string(config.igate_ssid) + " verified, server T2TEST\r\n";
        assert(link.poll(raw) == Event::Verified && link.connected());
    };
    const std::function<void()> changes[] = {
        [] { strcpy(config.igate_host, "other"); }, [] { config.aprs_port = 24580; },
        [] { strcpy(config.igate_filter, "m/10"); }, [] { strcpy(config.igate_mycall, "HS5TQB"); },
        [] { config.igate_ssid = 5; }};
    login();
    for (const auto &change : changes)
    {
        const int connections = attempts;
        link.poll(raw);
        assert(online && link.connected() && attempts == connections);
        change();
        link.poll(raw);
        assert(!online && !link.connected());
        login();
        assert(attempts == connections + 1 && server == std::string(config.igate_host) + ":" + std::to_string(config.aprs_port));
        assert(output.find("user " + std::string(config.igate_mycall) + "-" + std::to_string(config.igate_ssid) + " ") == 0);
        assert(output.find(" filter " + std::string(config.igate_filter) + "\r\n") != std::string::npos);
    }
    online = false; // the server closes
    link.poll(raw);
    assert(link.state() == AprsIsState::Lost);
    now += 60000;
    link.poll(raw);
    assert(link.state() == AprsIsState::Connecting);
    now += 10000;
    link.poll(raw);
    assert(link.state() == AprsIsState::NoAnswer && !online);
    // A call sign that does not fit with its SSID says so, with and without a connection.
    login();
    strcpy(config.igate_mycall, "HS5TQABC");
    link.poll(raw);
    assert(link.state() == AprsIsState::BadCall && !online);
    now += 60000;
    link.poll(raw);
    assert(link.state() == AprsIsState::BadCall && !online);
    config.igate_en = false;
    link.poll(raw);
    assert(link.state() == AprsIsState::Off);
    config = before;
    link.poll(raw);
    puts("A changed server, port, filter or call sign connects again");
}

// A connection that breaks without a word ends after two minutes, and the next follows.
static void checkSilence()
{
    using Event = AprsIsSession::Event;
    char raw[300]{};
    AprsIsLink link;
    now = UINT32_MAX - 90000;
    link.poll(raw);
    const int connections = attempts;
    const auto login = [&](const char *status) {
        input = "# aprsc 2.1\r\n";
        link.poll(raw);
        input = std::string("# logresp HS5TQA-10 ") + status + ", server T2TEST\r\n";
        link.poll(raw);
        assert(link.receiving());
    };
    login("verified");
    for (int i = 0; i < 2; ++i)
    {
        now += 20000;
        input = "# aprsc 2.1 heartbeat\r\n";
        assert(link.poll(raw) == Event::Comment);
    }
    now += 119999;
    link.poll(raw);
    assert(online && link.connected());
    // The task was busy elsewhere: what came meanwhile counts first.
    now += 500000;
    input = "W1AW>APRS:>hello\r\n";
    assert(link.poll(raw) == Event::Packet && online && link.connected());
    now += 120000;
    link.poll(raw);
    assert(!online && !link.connected() && link.state() == AprsIsState::Lost && attempts == connections);
    now += 4999;
    link.poll(raw);
    assert(attempts == connections);
    ++now;
    link.poll(raw);
    assert(attempts == connections + 1 && online);
    login("unverified");
    // No heartbeat was seen on this connection.
    now += 1799999;
    link.poll(raw);
    assert(online && link.receiving());
    ++now;
    link.poll(raw);
    assert(!online && !link.receiving() && link.state() == AprsIsState::Lost);
    puts("A silent connection ends, and one with lines to read does not");
}

// A full send buffer holds nobody up and keeps the link: lwIP calls it full also while a
// few lines wait for their ACK. Only a buffer that stays full ends the connection.
static void checkFullBuffer(int fullPipe)
{
    using Event = AprsIsSession::Event;
    using Clock = std::chrono::steady_clock;
    char raw[300]{};
    AprsIsLink link;
    link.poll(raw);
    input = "# aprsc 2.1\r\n";
    link.poll(raw);
    input = "# logresp HS5TQA-10 verified, server T2TEST\r\n";
    assert(link.poll(raw) == Event::Verified && link.writeLine("line"));
    output.clear();
    const int writable = socketFd;
    const auto refused = [&] {
        const auto start = Clock::now();
        assert(!link.writeLine("line") && output.empty());
        assert(Clock::now() - start < std::chrono::milliseconds(100));
        assert(online && link.connected());
    };
    const auto pass = [&](uint32_t ms) {
        now += ms;
        link.poll(raw);
    };
    // A stall that ends in time costs nothing, and the next one counts from its own start.
    for (int stall = 0; stall < 2; ++stall)
    {
        socketFd = fullPipe;
        refused();
        pass(9999);
        assert(online && link.connected());
        refused();
        socketFd = writable;
        pass(1);
        assert(link.writeLine("line") && output == "line\r\n");
        output.clear();
        now += 20000;
    }
    // Room that only poll() saw ends the stall too.
    socketFd = fullPipe;
    refused();
    socketFd = writable;
    pass(1);
    socketFd = fullPipe;
    pass(10000);
    assert(online);
    refused();
    pass(9999);
    assert(online && link.connected());
    pass(1);
    assert(!online && !link.connected() && link.state() == AprsIsState::Lost);
    // The next connection starts with no stall.
    socketFd = writable;
    pass(5000);
    input = "# aprsc 2.1\r\n";
    link.poll(raw);
    input = "# logresp HS5TQA-10 verified, server T2TEST\r\n";
    assert(link.poll(raw) == Event::Verified && link.writeLine("line"));
    puts("A full send buffer ends the connection after 10 seconds, and not before");
}

int main()
{
    using Event = AprsIsSession::Event;
    int free[2], full[2];
    assert(!pipe(free) && !pipe(full) && !fcntl(full[1], F_SETFL, O_NONBLOCK));
    const char fill[4096] = {};
    while (write(full[1], fill, sizeof(fill)) > 0)
        ;
    socketFd = free[1];
    char raw[300]{};
    AprsIsLink link;
    now = UINT32_MAX - 1000;
    link.poll(raw);
    assert(attempts == 1 && !link.connected() && output.empty() && link.state() == AprsIsState::NoServer);
    accept = true;
    now += 4999;
    link.poll(raw);
    assert(attempts == 1);
    ++now;
    link.poll(raw);
    assert(attempts == 2 && !link.connected() && link.state() == AprsIsState::Connecting);
    input = "# aprsc 2.";
    link.poll(raw);
    assert(output.empty());
    input = "1.0\r\n";
    link.poll(raw);
    assert(output == "user HS5TQA-10 pass 123 vers ESP32APRS_LoRa V1.0x filter r/12/101/25\r\n");
    output.clear();
    assert(!link.writeLine("W1AW>APRS:>test"));
    input = "# logresp HS5TQA-10 verified, server T2TEST\r\n";
    assert(link.poll(raw) == Event::Verified && link.connected() && link.state() == AprsIsState::Verified);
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
    assert(!link.writeLine("line") && !link.connected() && output == "line\r");
    link.poll(raw);
    assert(!online);
    now += 5000;
    shortWrite = false;
    link.poll(raw);
    assert(online);
    input = "# aprsc 2.1\r\n";
    link.poll(raw);
    input = "# logresp HS5TQA-10 unverified, server T2TEST\r\n";
    assert(link.poll(raw) == Event::ReadOnly && link.state() == AprsIsState::ReadOnly);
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
    budget = SIZE_MAX;
    checkChangedSettings();
    checkSilence();
    checkFullBuffer(full[1]);
    puts("Read-only login, Mode B busy/deferred deletion, wake and short login passed");
    puts("Offline TCP link passed: retry, split banner, login, gate, split RX, long line, short write");
}
