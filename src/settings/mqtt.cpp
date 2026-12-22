#include "settings/groups.h"
#include "settings/placed.h"

#ifdef MQTT
#include <cstring>

namespace fw::settings {
namespace {

constexpr Field brokerRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, en_mqtt)},
    {"server", nullptr, Kind::Text, 0, 0, Host, SETTINGS_MEMBER(Configuration, mqtt_host)},
    {"port", nullptr, Kind::Number, 1, 65535, Whole, SETTINGS_MEMBER(Configuration, mqtt_port)},
    {"user", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, mqtt_user)},
    {"password", nullptr, Kind::Secret, 0, 0, 0, SETTINGS_MEMBER(Configuration, mqtt_pass)},
};
constexpr auto broker = place(brokerRows);
static_assert(broker.size <= maxDraft);

void narrowBroker(unsigned index, const void *draft, Limits &limits)
{
    limits.needed = index == broker.at("server") && broker.flag(0, draft);
}

struct Topics
{
    char topic[sizeof(Configuration::mqtt_topic)];
    char subscribe[sizeof(Configuration::mqtt_subscribe)];
    bool packets, weather;
};
constexpr Field topicFields[] = {
    {"topic", nullptr, Kind::Text, 0, 0, Needed, SETTINGS_MEMBER(Topics, topic)},
    {"mqtt_packets", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Topics, packets)},
    {"mqtt_weather", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Topics, weather)},
    {"subscribe", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Topics, subscribe)},
};
static_assert(sizeof(Topics) <= maxDraft);

void readTopics(const void *live, void *draft, unsigned)
{
    const auto &c = *static_cast<const Configuration *>(live);
    auto &topics = *static_cast<Topics *>(draft);
    std::memcpy(topics.topic, c.mqtt_topic, sizeof(topics.topic));
    std::memcpy(topics.subscribe, c.mqtt_subscribe, sizeof(topics.subscribe));
    topics.packets = c.mqtt_topic_flag & MQTT_TOPIC_TNC;
    topics.weather = c.mqtt_topic_flag & MQTT_TOPIC_WX;
}
void writeTopics(void *live, const void *draft, unsigned)
{
    auto &c = *static_cast<Configuration *>(live);
    const auto &topics = *static_cast<const Topics *>(draft);
    std::memcpy(c.mqtt_topic, topics.topic, sizeof(topics.topic));
    std::memcpy(c.mqtt_subscribe, topics.subscribe, sizeof(topics.subscribe));
    c.mqtt_topic_flag = (c.mqtt_topic_flag & ~(MQTT_TOPIC_TNC | MQTT_TOPIC_WX)) | (topics.packets ? MQTT_TOPIC_TNC : 0) |
                        (topics.weather ? MQTT_TOPIC_WX : 0);
}

} // namespace

extern const Group mqttGroup = broker.group(narrowBroker);
extern const Group mqttTopicsGroup{topicFields, 4, sizeof(Topics), nullptr, readTopics, writeTopics};

} // namespace fw::settings
#endif
