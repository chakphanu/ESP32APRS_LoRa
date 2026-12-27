#pragma once

#include <string>
#include <cstring>
#include <stdint.h>

struct Socket
{
    bool up = true;
    std::string output;
    bool connected() const { return up; }
    size_t remaining = SIZE_MAX;
    void stop() { up = false; }
    size_t write(const char *buf, size_t n)
    {
        if (!up) return 0;
        if (n > remaining) n = remaining;
        remaining -= n;
        output.append(buf, n);
        return n;
    }
    size_t write(const char *buf) { return write(buf, strlen(buf)); }
    size_t write(const uint8_t *buf, size_t n) { return write(reinterpret_cast<const char *>(buf), n); }
    bool writeLine(const char *buf, size_t n)
    {
        if (write(buf, n) == n && write("\r\n") == 2) return true;
        stop();
        return false;
    }
    bool endOk = true;
    unsigned begins = 0, ends = 0;
    bool beginPacket(const char *, int) { ++begins; return up; }
    int endPacket() { ++ends; return up && endOk; }
};
using NetworkUDP = Socket;
