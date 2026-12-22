#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using byte = uint8_t;
struct String : std::string
{
    using std::string::string;
};
static void log_d(const char *, ...) {}
#define MQTT_MAX_HEADER_SIZE 5
#define RF_CHANNEL 1

static struct
{
    bool at_cmd_mqtt;
    char mqtt_topic[16] = "station/out";
} config;

static std::vector<std::string> queued, commands, published;
static size_t replyRoom;

static bool pkgTxPush(const char *info, size_t length, int delay, uint8_t channel)
{
    assert(!delay && channel == RF_CHANNEL);
    queued.emplace_back(info, length);
    return true;
}

enum class AtSource { Mqtt };
static String handleATCommand(String command, AtSource, size_t room)
{
    commands.push_back(command);
    replyRoom = room;
    return "OK";
}

static struct
{
    std::vector<byte> buffer;
    size_t getBufferSize() const { return 512; }
    void publish(const char *topic, const char *text)
    {
        assert(!strcmp(topic, config.mqtt_topic));
        // The client builds the outgoing packet over the received one.
        std::fill(buffer.begin(), buffer.end(), '#');
        published.push_back(text);
    }
} clientMQTT;

#include "callback.inc"

static void receive(const std::string &text)
{
    clientMQTT.buffer.assign(text.begin(), text.end());
    clientMQTT.buffer.shrink_to_fit();
    char topic[] = "station/in";
    mqtt_callback(topic, clientMQTT.buffer.data(), clientMQTT.buffer.size());
}

int main()
{
    receive("N0CALL>APE32L:>hello");
    receive("A");
    receive("");
    assert(queued == (std::vector<std::string>{"N0CALL>APE32L:>hello", "A", ""}) && commands.empty());

    // Commands are neither run nor sent on the air while they are disabled.
    receive("AT+VER?");
    assert(queued.size() == 3 && commands.empty() && published.empty());
    config.at_cmd_mqtt = true;
    receive("AT+VER?");
    assert(queued.size() == 3 && commands.size() == 1 && commands[0] == "AT+VER?");
    assert(published.size() == 1 && published[0] == "OK" && replyRoom == 512 - 5 - 2 - strlen("station/out"));
    puts("MQTT callback passed");
}
