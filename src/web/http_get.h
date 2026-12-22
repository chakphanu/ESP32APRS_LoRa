#pragma once

#include <WiFi.h>
#include <cstddef>
#include <cstdint>

namespace fw::web {

// One GET over plain http, for a task that may wait. HTTPClient always links
// NetworkClientSecure and mbedTLS, about 13 KB of flash.
//
// The whole transfer has a limit and each silence has one, in milliseconds. So a
// server that sends a character now and then does not hold the task for ever. Only
// the question for the address of the server has a limit of its own, in lwIP.
class HttpGet
{
public:
    HttpGet(uint32_t whole, uint32_t silence) : whole_(whole), silence_(silence), start_(millis()) {}
    ~HttpGet() { client_.stop(); }
    HttpGet(const HttpGet &) = delete;
    HttpGet &operator=(const HttpGet &) = delete;

    // Asks and reads the head of the answer. False without one.
    bool begin(const char *url);
    // The next part of the content. 0 at its end, and when the server gives up.
    size_t read(uint8_t *out, size_t size);
    // Nothing of the content is missing.
    bool complete() const { return complete_; }

    int status() const { return status_; }
    // -1 if the server does not tell.
    long size() const { return size_; }

private:
    static constexpr long toTheEnd = -1;

    uint32_t left() const;
    size_t receive(uint8_t *out, size_t size);
    bool readLine(char *line, size_t capacity);
    bool nextChunk();

    WiFiClient client_;
    const uint32_t whole_, silence_, start_;
    int status_ = -1;
    long size_ = -1;
    long rest_ = toTheEnd; // of the content, or of the present chunk
    bool chunked_ = false, inChunk_ = false, complete_ = false;
};

} // namespace fw::web
