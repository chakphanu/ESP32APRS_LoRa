#pragma once

#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>

extern std::string input, output, server;
extern bool online, accept, shortWrite;
extern int attempts, socketFd;
extern size_t budget;

class WiFiClient {
public:
    bool connect(const char *host, int port, int) { ++attempts; server = host + (':' + std::to_string(port)); return online = accept; }
    void stop() { online = false; input.clear(); }
    void setNoDelay(bool) {}
    bool connected() { return online; }
    int fd() const { return online ? socketFd : -1; }
    int available() { return input.size(); }
    int read() {
        if (input.empty()) return -1;
        int c = (unsigned char)input[0]; input.erase(0, 1); return c;
    }
    size_t write(const uint8_t *data, size_t len) {
        assert(online);
        if (shortWrite) --len;
        if (len > budget) len = budget;
        budget -= len;
        output.append((const char *)data, len);
        return len;
    }
    size_t write(const char *s) { return write((const uint8_t *)s, strlen(s)); }
};
