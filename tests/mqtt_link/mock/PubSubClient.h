#pragma once

#include "WiFiClient.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#define MQTT_MAX_HEADER_SIZE 5

struct Killed {};

// Like the library: one unprotected buffer for both directions, and a pointer
// to the host name of the caller.
class PubSubClient
{
public:
    using Callback = void (*)(char *, uint8_t *, unsigned int);
    // The client that the owner builds, for the test to look into.
    static inline PubSubClient *built = nullptr;
    PubSubClient() = default;
    // The global client simulates a failed constructor allocation. A default
    // client stands in for an already allocated buffer between tests.
    explicit PubSubClient(WiFiClient &) : allocated(false), canAllocate(false) { built = this; }
    bool allocated = true, canAllocate = true;
    unsigned resizeAttempts = 0;
    bool setBufferSize(uint16_t size)
    {
        assert(size == sizeof(buffer));
        ++resizeAttempts;
        allocated = allocated || canAllocate;
        return allocated;
    }
    std::vector<std::string> log;      // What the broker sees.
    std::vector<std::string> incoming; // One per loop().
    bool brokerUp = true;
    int failAfter = -1, killAfter = -1; // Publishes until the socket breaks or the task dies.
    bool stuck = false;                 // Connected, but every write times out.
    unsigned timeouts = 0;
    void (*onPublish)() = nullptr;      // What another task does meanwhile.
    const char *host = nullptr;
    uint16_t port = 0, timeout = 15;

    bool connected() { assert(allocated); return socket; }
    int state() { return socket ? 0 : -1; }
    void setServer(const char *name, uint16_t number) { host = name, port = number; }
    void setCallback(Callback function) { callback = function; }
    void setSocketTimeout(uint16_t seconds) { timeout = seconds; }
    uint16_t getBufferSize() { return sizeof(buffer); }
    bool connect(const char *id) { return connect(id, "", ""); }
    bool connect(const char *id, const char *user, const char *pass)
    {
        assert(allocated);
        ++attempts;
        assert(timeout == 5);
        socket = brokerUp;
        if (socket)
            log.push_back(std::string("connect ") + id + " " + host + " " + std::to_string(port) + " " + user + ":" + pass);
        return socket;
    }
    void disconnect()
    {
        assert(allocated);
        if (socket)
            log.push_back("disconnect");
        socket = false;
    }
    bool subscribe(const char *topic)
    {
        log.push_back(std::string("subscribe ") + topic);
        return socket;
    }
    bool publish(const char *topic, const char *text)
    {
        return publish(topic, reinterpret_cast<const uint8_t *>(text), strlen(text));
    }
    bool publish(const char *topic, const uint8_t *payload, unsigned int length)
    {
        assert(allocated);
        if (!killAfter--)
            throw Killed();
        if (!failAfter--)
            socket = false;
        if (!socket || MQTT_MAX_HEADER_SIZE + 2 + strlen(topic) + length > sizeof(buffer))
            return false;
        if (stuck)
        {
            ++timeouts;
            return false;
        }
        char *out = stpcpy(buffer, topic);
        *out++ = ' ';
        memcpy(out, payload, length);
        log.emplace_back(buffer, out + length);
        if (onPublish)
            onPublish();
        return true;
    }
    bool loop()
    {
        assert(allocated);
        if (incoming.empty())
            return socket;
        const std::string text = incoming.front();
        incoming.erase(incoming.begin());
        // Exactly as long as the payload, so that a read past it is found.
        std::vector<uint8_t> payload(text.begin(), text.end());
        payload.shrink_to_fit();
        payload.reserve(1);
        char topic[] = "station/in";
        callback(topic, payload.data(), payload.size());
        return socket;
    }

    bool socket = false;
    unsigned attempts = 0;

private:
    Callback callback = nullptr;
    char buffer[MQTT_MAX_PACKET_SIZE];
};
