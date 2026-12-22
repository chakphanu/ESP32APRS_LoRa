#pragma once

#include <WiFiClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <atomic>
#include "aprs_is_session.h"
#include "config.h"
#include "network/aprs_is.h"

namespace fw::network {

// taskNetwork owns the handshake and input. Web changes only request a
// reset. Serialize complete output lines with disconnect and reconnect.
class AprsIsLink
{
    using Event = AprsIsSession::Event;
    WiFiClient socket;
    AprsIsSession session;
    std::atomic<Event> active{Event::None};
    std::atomic<bool> stopRequested{false};
    std::atomic<AprsIsState> reason{AprsIsState::Connecting}; // while the link is not active
    uint16_t port = 0;
    char host[sizeof(config.igate_host)] = {};
    char filter[sizeof(config.igate_filter)] = {};
    char wire[512]; // The line on its way out with its CRLF, under the mutex.
    bool full = false; // The send buffer had no room at fullSince and was not seen with room since.
    uint32_t fullSince = 0;
    StaticSemaphore_t storage;
    const SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&storage);

    void close(AprsIsState why);
    Event service();

public:
    void stop();
    bool stopNetworkTask(TaskHandle_t &task);
    bool connected() const;
    bool receiving() const;
    AprsIsState state() const;
    Event poll(char (&raw)[300]);
    bool writeLine(const char *data, size_t len);
    bool writeLine(const char *text);
};

extern AprsIsLink aprsClient;

} // namespace fw::network
