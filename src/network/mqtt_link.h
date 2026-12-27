#pragma once

#include "network/mqtt.h"

#ifdef MQTT
#include <PubSubClient.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <string_view>
#include "config.h"
#include "mqtt_session.h"
#include "publish_queue.h"

namespace fw::network {

// taskNetwork owns the client, its socket and its only buffer. Other tasks
// hand over copies, read the status or request a reset, and never wait.
class MqttLink
{
public:
    explicit MqttLink(PubSubClient &client);
    MqttLink(const MqttLink &) = delete;
    MqttLink &operator=(const MqttLink &) = delete;

    // Any task. False drops the message: offline, too long or no free slot.
    bool publish(std::string_view topic, std::string_view payload);
    bool connected() const { return online; }
    uint32_t refused() const { return refusals; }
    // Any task. The owner closes the connection and applies the settings.
    void reconnect() { resetRequested = true; }

    // Owner only, on every pass. Contains all calls to the client.
    void service(bool linkUp);
    // Only while the owner is held at its safe point, before it is suspended
    // or deleted. The caller must not wait for the socket, so the next pass of
    // the owner closes it.
    void parked()
    {
        setOnline(false);
        resetRequested = true;
    }

private:
    // Exactly what publish() of the client can take with its buffer, so the
    // queue never refuses a message that the client would send.
    using Queue = PublishQueue<8, MQTT_MAX_PACKET_SIZE - MQTT_MAX_HEADER_SIZE - 2>;

    // The client keeps a pointer to the host name.
    struct Settings
    {
        decltype(config.mqtt_host) host;
        decltype(config.mqtt_user) user;
        decltype(config.mqtt_pass) pass;
        decltype(config.mqtt_topic) topic;
        decltype(config.mqtt_subscribe) subscribe;
        uint16_t port;
    };

    bool prepareBuffer();
    void setOnline(bool value);
    void connect();
    void close();
    void sendQueued();

    PubSubClient &client;
    MqttSession session;
    Settings settings{};
    bool bufferReady = false; // Owner only. Retained across reconnects and task restarts.
    std::atomic<bool> online{false};
    std::atomic<bool> resetRequested{false};
    std::atomic<uint32_t> refusals{0};
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED; // For queue, and online with it.
    Queue queue;
};

extern MqttLink mqttLink;

} // namespace fw::network
#else
namespace fw::network {

// Without MQTT there is no connection to serve or to close.
struct NoMqttLink
{
    void service(bool) {}
    void parked() {}
};
inline NoMqttLink mqttLink;

} // namespace fw::network
#endif
