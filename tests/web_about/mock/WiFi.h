#pragma once
// The network of the device, and a server that answers with a fixed text.
#include <AsyncTCP.h>
#include <string>

struct WiFiMock
{
    std::string name;
    bool isConnected() const { return !name.empty(); }
    String SSID() const { return name.c_str(); }
    String macAddress() const { return "00:00:5E:00:53:01"; }
    int channel() const { return 6; }
    int getTxPower() const { return 78; }
    IPAddress localIP() const { return {}; }
    IPAddress gatewayIP() const { return {}; }
    IPAddress dnsIP() const { return {}; }
    int hostByName(const char *name, IPAddress &address);
};
extern WiFiMock WiFi;

struct WiFiClient
{
    static std::string answer, request, host;
    static int port;
    static bool reachable;
    static bool open;          // The server keeps the connection after its answer.
    static unsigned pace;      // Milliseconds from one character of the answer to the next.
    static int32_t patience;   // How long connect() may take.
    size_t at = 0;
    unsigned long since = millis();

    int connect(IPAddress, uint16_t on, int32_t timeout)
    {
        port = on;
        patience = timeout;
        request.clear();
        since = millis();
        if (!reachable)
            testTime += timeout;
        return reachable;
    }
    template <class... Values> void printf(const char *format, Values... values)
    {
        char text[600];
        snprintf(text, sizeof(text), format, values...);
        request += text;
    }
    int available() const
    {
        const size_t arrived = pace ? std::min<size_t>((millis() - since) / pace, answer.size()) : answer.size();
        return arrived - at;
    }
    bool connected() const { return open || at < answer.size(); }
    int read(uint8_t *out, size_t size)
    {
        assert(size <= size_t(available()));
        std::memcpy(out, answer.data() + at, size);
        at += size;
        return size;
    }
    void stop() {}
};
inline int WiFiMock::hostByName(const char *name, IPAddress &address)
{
    WiFiClient::host = name;
    address = IPAddress(1);
    return 1;
}
