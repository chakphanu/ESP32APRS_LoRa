#pragma once

#ifdef MQTT
#include <cstdint>
#include <string_view>

// For every task. The client itself belongs to taskNetwork (src/network/mqtt.cpp).
namespace fw::network {

// Hand a message to the network task. Never waits. False if it is dropped.
bool mqttPublish(std::string_view topic, std::string_view payload);
bool mqttConnected();
// Messages dropped since the start although the link was up: queue full or too long.
uint32_t mqttRefused();
// Close the connection and connect again with the present settings.
void mqttReconnect();

} // namespace fw::network
#else
namespace fw::network {

inline bool mqttConnected() { return false; }
inline void mqttReconnect() {}

} // namespace fw::network
#endif
