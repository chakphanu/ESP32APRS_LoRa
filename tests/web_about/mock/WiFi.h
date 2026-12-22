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
};
extern WiFiMock WiFi;

struct WiFiClient
{
    static std::string answer, request, host;
    static int port;
    static bool reachable;
    size_t at = 0;

    void setTimeout(uint32_t) {}
    int connect(const char *to, uint16_t on, int32_t)
    {
        host = to;
        port = on;
        request.clear();
        return reachable;
    }
    template <class... Values> void printf(const char *format, Values... values)
    {
        char text[600];
        snprintf(text, sizeof(text), format, values...);
        request += text;
    }
    int available() const { return answer.size() - at; }
    bool connected() const { return available(); }
    String readStringUntil(char end)
    {
        const size_t stop = std::min(answer.find(end, at), answer.size());
        const std::string line = answer.substr(at, stop - at);
        at = std::min(stop + 1, answer.size());
        return line.c_str();
    }
    int readBytes(uint8_t *out, size_t size)
    {
        size = std::min(size, answer.size() - at);
        std::memcpy(out, answer.data() + at, size);
        at += size;
        return size;
    }
    void stop() {}
};
