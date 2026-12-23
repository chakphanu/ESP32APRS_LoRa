#pragma once

#include <string_view>

namespace fw::network {
// For every task. The client itself belongs to taskNetwork (src/network/mqtt.cpp).
// Hand a message to the network task. Never waits. False if it is dropped.
// Defined with MQTT only: call it under a condition on the feature.
bool mqttPublish(std::string_view topic, std::string_view payload);
} // namespace fw::network

#ifdef MQTT
#include <cstdint>

namespace fw::network {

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
