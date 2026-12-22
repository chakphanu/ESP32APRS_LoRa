#include "mqtt_connection.h"

#ifdef MQTT
#include "main.h"
#include "handleATCommand.h"

void mqtt_reconnect()
{
    // Loop until we're reconnected
    if (!clientMQTT.connected())
    {
        char strCID[13];
        uint64_t chipid = ESP.getEfuseMac();
        sprintf(strCID, "%04X%08X", (uint16_t)(chipid >> 32), (uint32_t)chipid);
        log_d("Attempting MQTT connection...");
        // Attempt to connect
        char idMqtt[50];
        sprintf(idMqtt, "%s", strCID);
        // if (strlen(config.wx_object) > 3)
        // {
        //     strcat(idMqtt, "_");
        //     strcat(idMqtt, config.wx_object);
        // }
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
            char payload[20];
            // char topic[50];
            // if (strlen(config.wx_object) > 3)
            //     sprintf(topic, "/%s/status", config.wx_object);
            // else
            //     sprintf(topic, "/%s/status", config.wx_mycall);
            sprintf(payload, "Connected");

            clientMQTT.publish(config.mqtt_topic, payload);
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

void mqtt_callback(char *topic, byte *payload, unsigned int length)
{
    byte *payload_ptr = (byte *)calloc(1, length + 1);
    if (payload_ptr == NULL)
    {
        log_d("MQTT No memory");
        return;
    }
    memset(payload_ptr, 0, length + 1);
    memcpy(payload_ptr, payload, length);
    log_d("MQTT Message arrived on topic [%s] with length %d", topic, length);
    if (payload_ptr[0] == 'A' && payload_ptr[1] == 'T')
    {
        if (config.at_cmd_mqtt)
        {
            log_d("AT-Command received: %s", payload_ptr);
            // publish() sends nothing if the packet does not fit its buffer.
            const size_t overhead = MQTT_MAX_HEADER_SIZE + 2 + strlen(config.mqtt_topic);
            const size_t buffer = clientMQTT.getBufferSize();
            String ret = handleATCommand(String((char *)payload_ptr), AtSource::Mqtt, buffer > overhead ? buffer - overhead : 0);
            log_d("AT-Command response: %s", ret.c_str());
            clientMQTT.publish(config.mqtt_topic, ret.c_str());
        }
    }
    else
    {
        pkgTxPush((const char *)payload_ptr, length, 0, RF_CHANNEL);
    }
    free(payload_ptr);
}

#endif // MQTT
