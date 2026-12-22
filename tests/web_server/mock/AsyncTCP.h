#pragma once
#include <Arduino.h>
#include <utility>

struct IPAddress
{
    operator int() const { return 0; }
    String toString() const { return "192.0.2.1"; }
};

class AsyncClient
{
public:
    using Event = void (*)(void *, AsyncClient *);
    using Data = void (*)(void *, AsyncClient *, void *, size_t);
    using Ack = void (*)(void *, AsyncClient *, size_t, uint32_t);
    static inline std::string output;
    static inline unsigned alive = 0;
    Event gone = nullptr;
    Data data = nullptr;
    Ack acked = nullptr;
    size_t unacked = 0;
    void *owner = nullptr;

    AsyncClient() { ++alive; }
    ~AsyncClient() { --alive; }
    void onError(void (*)(void *, AsyncClient *, int8_t), void *) {}
    void onAck(Ack callback, void *) { acked = callback; }
    // The other side has taken what was written since the last call.
    void acknowledge()
    {
        if (acked && gone)
            acked(owner, this, std::exchange(unacked, 0), 0);
    }
    void onTimeout(void (*)(void *, AsyncClient *, uint32_t), void *) {}
    void onPoll(Event, void *) {}
    void onDisconnect(Event callback, void *argument) { gone = callback; owner = argument; }
    void onData(Data callback, void *) { data = callback; }
    void setRxTimeout(uint32_t) {}
    bool canSend() const { return true; }
    size_t space() const { return 5744; }
    size_t write(const char *text, size_t length)
    {
        output.append(text, length);
        unacked += length;
        return length;
    }
    // As in the library, the disconnect callback deletes this client.
    void close(bool = false)
    {
        if (const Event callback = std::exchange(gone, nullptr))
            callback(owner, this);
    }
    void free() {}
    bool connected() const { return gone; }
    IPAddress remoteIP() const { return {}; }
    IPAddress localIP() const { return {}; }
};

class AsyncServer
{
public:
    explicit AsyncServer(uint16_t) { last = this; }
    AsyncServer(IPAddress, uint16_t) {}
    static inline AsyncServer *last = nullptr;
    void onClient(void (*callback)(void *, AsyncClient *), void *argument) { accept = callback; owner = argument; }
    void setNoDelay(bool) {}
    void begin() {}
    void end() {}
    void (*accept)(void *, AsyncClient *) = nullptr;
    void *owner = nullptr;
};
