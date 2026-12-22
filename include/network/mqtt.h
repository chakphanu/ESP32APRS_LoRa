#pragma once

#ifdef MQTT
#include <PubSubClient.h>
#include <string_view>

// taskNetwork owns this client. Use the functions below from other tasks.
extern PubSubClient clientMQTT;

namespace fw::network {

// Hand a message to the network task. Never waits. False if it is dropped.
bool mqttPublish(std::string_view topic, std::string_view payload);
bool mqttConnected();
// Close the connection and connect again with the present settings.
void mqttReconnect();

} // namespace fw::network
#endif
