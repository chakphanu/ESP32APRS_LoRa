#pragma once
#include <Arduino.h>
#include <functional>
#include <utility>

struct IPAddress
{
    IPAddress() = default;
    explicit IPAddress(uint32_t from) : value(from) {}
    operator uint32_t() const { return value; }
    String toString() const { return "192.0.2.1"; }
    uint32_t value = 0;
};

class AsyncClient
{
public:
    using Event = std::function<void(void *, AsyncClient *)>;
    using Data = std::function<void(void *, AsyncClient *, void *, size_t)>;
    using Ack = std::function<void(void *, AsyncClient *, size_t, uint32_t)>;
    static inline std::string output;
    static inline unsigned alive = 0;
    Event gone = nullptr;
    Event polled = nullptr;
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
    void onTimeout(std::function<void(void *, AsyncClient *, uint32_t)>, void *) {}
    void setNoDelay(bool) {}
    void onPoll(Event callback, void *) { polled = callback; }
    void poll() { polled(owner, this); }
    void onDisconnect(Event callback, void *argument) { gone = callback; owner = argument; }
    void onData(Data callback, void *) { data = callback; }
    // As AsyncClient::_recv: it uses the client after the callback, so a callback
    // must not close it.
    void receive(void *bytes, size_t length)
    {
        ackNow = true;
        data(owner, this, bytes, length);
        if (ackNow)
            ++received;
    }
    bool ackNow = true;
    unsigned received = 0;
    void ackLater() { ackNow = false; }
    int refuseAfter = -1;
    size_t writeLimit = SIZE_MAX;
    size_t add(const char *text, size_t length) { return write(text, length); }
    bool send() { return true; }
    void setRxTimeout(uint32_t) {}
    bool canSend() const { return true; }
    size_t space() const { return 5744; }
    size_t write(const char *text, size_t length)
    {
        if (refuseAfter == 0) {
            refuseAfter = -1;
            return 0;
        }
        if (refuseAfter > 0)
            --refuseAfter;
        if (length > writeLimit)
            length = writeLimit;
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
    bool connected() const { return bool(gone); }
    uint16_t remotePort() const { return 0; }
    static inline uint32_t peer = 0; // the address of the next client
    IPAddress remoteIP() const { return IPAddress(from); }
    uint32_t from = peer;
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
