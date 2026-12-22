#include "http_get.h"
#include <Arduino.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace fw::web {

uint32_t HttpGet::left() const
{
    const uint32_t past = millis() - start_;
    return past < whole_ ? whole_ - past : 0;
}

bool HttpGet::begin(const char *url)
{
    constexpr char scheme[] = "http://";
    if (std::strncmp(url, scheme, sizeof(scheme) - 1))
        return false;
    const char *const server = url + sizeof(scheme) - 1;
    const size_t length = std::strcspn(server, "/");
    const char *const path = server[length] ? server + length : "/";
    char host[128];
    if (!length || length >= sizeof(host))
        return false;
    std::memcpy(host, server, length);
    host[length] = 0;
    uint16_t port = 80;
    char *const colon = std::strchr(host, ':');
    if (colon)
    {
        *colon = 0;
        port = std::atoi(colon + 1);
    }

    IPAddress address;
    if (!WiFi.hostByName(host, address) || !left() || !client_.connect(address, port, int32_t(std::min(left(), silence_))))
        return false;
    if (colon)
        *colon = ':';
    client_.printf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: ESP32APRS_LoRa\r\nConnection: close\r\n\r\n", path, host);

    char line[128];
    if (!readLine(line, sizeof(line)) || std::strncmp(line, "HTTP/", 5))
        return false;
    const char *const code = std::strchr(line, ' ');
    status_ = code ? std::atoi(code) : -1;
    for (;;)
    {
        if (!readLine(line, sizeof(line)))
            return false;
        if (!*line)
            break;
        char *const value = std::strchr(line, ':');
        if (!value)
            continue;
        *value = 0;
        if (!strcasecmp(line, "content-length"))
            size_ = std::strtol(value + 1, nullptr, 10);
        else if (!strcasecmp(line, "transfer-encoding") && strcasestr(value + 1, "chunked"))
            chunked_ = true;
    }
    if (chunked_ || size_ < 0)
        size_ = -1;
    rest_ = chunked_ ? 0 : size_;
    complete_ = !chunked_ && size_ == 0;
    return true;
}

size_t HttpGet::receive(uint8_t *out, size_t size)
{
    for (const uint32_t since = millis(); left() && millis() - since < silence_;)
    {
        // The state first: the last bytes may arrive between the two questions.
        const bool open = client_.connected();
        const int ready = client_.available();
        if (ready > 0)
            return std::max(client_.read(out, std::min(size, size_t(ready))), 0);
        if (!open)
        {
            complete_ = !chunked_ && rest_ == toTheEnd;
            return 0;
        }
        delay(2);
    }
    return 0;
}

// What does not fit is left out. False if the line has no end.
bool HttpGet::readLine(char *line, size_t capacity)
{
    size_t length = 0;
    for (uint8_t c; receive(&c, 1);)
    {
        if (c == '\n')
        {
            if (length && line[length - 1] == '\r')
                --length;
            line[length] = 0;
            return true;
        }
        if (length + 1 < capacity)
            line[length++] = c;
    }
    return false;
}

bool HttpGet::nextChunk()
{
    char line[32];
    // An empty line ends the chunk before.
    if (inChunk_ && !readLine(line, sizeof(line)))
        return false;
    if (!readLine(line, sizeof(line)))
        return false;
    char *end;
    const long size = std::strtol(line, &end, 16);
    if (end == line || size < 0)
        return false;
    rest_ = size;
    inChunk_ = size > 0;
    complete_ = size == 0;
    return inChunk_;
}

size_t HttpGet::read(uint8_t *out, size_t size)
{
    if (complete_ || (chunked_ && rest_ == 0 && !nextChunk()))
        return 0;
    if (rest_ != toTheEnd)
        size = std::min(size, size_t(rest_));
    const size_t count = receive(out, size);
    if (rest_ != toTheEnd)
    {
        rest_ -= count;
        complete_ = !chunked_ && rest_ == 0;
    }
    return count;
}

} // namespace fw::web
