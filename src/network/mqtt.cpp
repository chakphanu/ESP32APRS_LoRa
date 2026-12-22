#include "mqtt_connection.h"

#ifdef MQTT
#include "main.h"
#include "handleATCommand.h"

void mqtt_reconnect()
{
    // Loop until we're reconnected
    if (!clientMQTT.connected())
    {
        char idMqtt[13];
        uint64_t chipid = ESP.getEfuseMac();
        snprintf(idMqtt, sizeof(idMqtt), "%04X%08X", (uint16_t)(chipid >> 32), (uint32_t)chipid);
        log_d("Attempting MQTT connection...");
        bool res = false;
        if (config.mqtt_user[0] != 0)
        {
            res = clientMQTT.connect(idMqtt, config.mqtt_user, config.mqtt_pass);
        }
        else
        {
            res = clientMQTT.connect(idMqtt);
        }
        if (res)
        {
            log_d("MQTT Connected");
            // Once connected, publish an announcement...
            clientMQTT.publish(config.mqtt_topic, "Connected");
            // ... and resubscribe
            clientMQTT.subscribe(config.mqtt_subscribe);
            delay(3000);
        }
        else
        {
            log_d("MQTT Failed, rc=%d ", clientMQTT.state());
        }
    }
}

namespace {

// Copy the payload at once: it lies in the buffer of the client, where a
// publish of another task may write while this one waits for the TX queue.
__attribute__((noinline)) void queueLine(const char *text, size_t length)
{
    char line[sizeof(txQueueType::Info)];
    if (length < sizeof(line))
        text = static_cast<const char *>(memcpy(line, text, length));
    // A longer line is refused, and counted, by its length alone.
    pkgTxPush(text, length, 0, RF_CHANNEL);
}

} // namespace

// The payload has no NUL after it.
void mqtt_callback(char *topic, byte *payload, unsigned int length)
{
    const char *text = reinterpret_cast<const char *>(payload);
    log_d("MQTT Message arrived on topic [%s] with length %d", topic, length);
    if (length >= 2 && text[0] == 'A' && text[1] == 'T')
    {
        if (config.at_cmd_mqtt)
        {
            log_d("AT-Command received: %.*s", int(length), text);
            // publish() sends nothing if the packet does not fit its buffer.
            const size_t overhead = MQTT_MAX_HEADER_SIZE + 2 + strlen(config.mqtt_topic);
            const size_t buffer = clientMQTT.getBufferSize();
            const String reply = handleATCommand(String(text, strnlen(text, length)), AtSource::Mqtt,
                                                 buffer > overhead ? buffer - overhead : 0);
            log_d("AT-Command response: %s", reply.c_str());
            clientMQTT.publish(config.mqtt_topic, reply.c_str());
        }
    }
    else
    {
        queueLine(text, length);
    }
}

#endif // MQTT
