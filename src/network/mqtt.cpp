#include "mqtt_link.h"

#include "main.h"
#include "app/memory_ledger.h"
#include "config_persistence.h"
#include "at_command.h"
#include <WiFiClient.h>
#include <algorithm>

namespace {

// The client takes its buffer when it is built, before setup().
WiFiClient brokerSocket;
PubSubClient brokerClient(brokerSocket);

} // namespace

namespace fw::network {

MqttLink mqttLink(brokerClient);
[[maybe_unused]] static const bool noted =
    (fw::memory::noteMemory("MQTT", fw::memory::Kind::Fixed, sizeof(mqttLink)),
     fw::memory::noteMemory("MQTT", fw::memory::Kind::Heap, brokerClient.getBufferSize()), true);

namespace {

// The owner serves nothing else while it waits for an answer of the broker.
constexpr uint16_t answerTimeoutSeconds = 5;

// Runs inside loop() of the client, so in the owner, which may publish here.
// The payload lies in the buffer of the client and has no NUL after it.
void received(char *topic, uint8_t *payload, unsigned int length)
{
    const char *text = reinterpret_cast<const char *>(payload);
    log_d("MQTT Message arrived on topic [%s] with length %d", topic, length);
    if (length < 2 || text[0] != 'A' || text[1] != 'T')
    {
        pkgTxPush(text, length, 0, RF_CHANNEL);
        return;
    }
    if (!config.at_cmd_mqtt)
        return;
    // publish() sends nothing if the packet does not fit its buffer.
    const size_t overhead = MQTT_MAX_HEADER_SIZE + 2 + strlen(config.mqtt_topic);
    const size_t buffer = brokerClient.getBufferSize();
    const String reply = handleATCommand(String(text, strnlen(text, length)), AtSource::Mqtt,
                                         buffer > overhead ? buffer - overhead : 0);
    // Only the name: the value may be a password.
    log_d("%.*s answered with %u bytes", int(std::min(std::string_view(text, length).find('='), size_t{length})), text, unsigned(reply.length()));
    brokerClient.publish(config.mqtt_topic, reply.c_str());
}

} // namespace

bool MqttLink::publish(std::string_view topic, std::string_view payload)
{
    portENTER_CRITICAL(&mux);
    const bool up = online;
    const bool queued = up && queue.push(topic, payload);
    portEXIT_CRITICAL(&mux);
    if (up && !queued)
        ++refusals;
    return queued;
}

// A message never outlives its connection.
void MqttLink::setOnline(bool value)
{
    portENTER_CRITICAL(&mux);
    const bool lost = online.exchange(value) && !value;
    if (!value)
        queue.clear();
    portEXIT_CRITICAL(&mux);
    if (lost)
        fw::memory::noteMemory("MQTT connection", fw::memory::Kind::Estimate, 0);
}

void MqttLink::service(bool linkUp)
{
    if (resetRequested.exchange(false))
    {
        close();
        session.restart();
    }
    // This also closes a socket that the peer has closed.
    setOnline(client.connected());
    switch (session.next(millis(), config.en_mqtt, linkUp, online))
    {
    case MqttSession::Step::Connect:
        connect();
        break;
    case MqttSession::Step::Serve:
        client.loop();
        sendQueued();
        break;
    case MqttSession::Step::Close:
        close();
        break;
    case MqttSession::Step::None:
        break;
    }
}

void MqttLink::connect()
{
    {
        const fw::settings::Read read;
        if (!read)
            return; // An edit is under way. Try on the next pass.
        memcpy(settings.host, config.mqtt_host, sizeof(settings.host));
        memcpy(settings.user, config.mqtt_user, sizeof(settings.user));
        memcpy(settings.pass, config.mqtt_pass, sizeof(settings.pass));
        memcpy(settings.topic, config.mqtt_topic, sizeof(settings.topic));
        memcpy(settings.subscribe, config.mqtt_subscribe, sizeof(settings.subscribe));
        settings.port = config.mqtt_port;
    }
    char id[13];
    const uint64_t chipid = ESP.getEfuseMac();
    snprintf(id, sizeof(id), "%04X%08X", (uint16_t)(chipid >> 32), (uint32_t)chipid);
    log_d("Attempting MQTT connection...");
    client.setServer(settings.host, settings.port);
    client.setCallback(received);
    client.setSocketTimeout(answerTimeoutSeconds);
    bool accepted;
    {
        const fw::memory::Estimate estimate("MQTT connection");
        accepted = settings.user[0] ? client.connect(id, settings.user, settings.pass) : client.connect(id);
    }
    if (!accepted)
    {
        log_d("MQTT Failed, rc=%d ", client.state());
        session.failed(millis());
        return;
    }
    log_d("MQTT Connected");
    session.connected();
    client.publish(settings.topic, "Connected");
    client.subscribe(settings.subscribe);
    setOnline(true);
}

// What was accepted before still goes out.
void MqttLink::close()
{
    sendQueued();
    client.disconnect();
    setOnline(false);
}

void MqttLink::sendQueued()
{
    // Not more than one full queue, even if a producer keeps adding.
    for (size_t i = 0; i < Queue::slots; ++i)
    {
        portENTER_CRITICAL(&mux);
        const auto *message = queue.front();
        portEXIT_CRITICAL(&mux);
        if (!message)
            return;
        const bool written = client.publish(message->topic(), message->payload(), message->length());
        portENTER_CRITICAL(&mux);
        queue.pop();
        portEXIT_CRITICAL(&mux);
        if (!written)
        {
            // Every message fits, so this is the socket. It can take ten
            // seconds to fail: do not try the next message in the same pass.
            log_w("MQTT publish failed, message dropped");
            return;
        }
    }
}

bool mqttPublish(std::string_view topic, std::string_view payload)
{
    const bool queued = mqttLink.publish(topic, payload);
    if (!queued)
        log_w("MQTT message of %u bytes dropped, %u refused since the start", unsigned(payload.size()), unsigned(mqttRefused()));
    return queued;
}

bool mqttConnected() { return mqttLink.connected(); }
uint32_t mqttRefused() { return mqttLink.refused(); }
void mqttReconnect() { mqttLink.reconnect(); }

} // namespace fw::network
