#pragma once
constexpr int MQTT_CONNECTED = 0;
// connected() is missing on purpose: it may close the socket of another task.
struct PubSubClient { int now = -1; int state() const { return now; } };
