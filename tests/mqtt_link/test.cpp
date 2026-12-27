#include "../../src/network/mqtt_link.h"
#include "at_command.h"
#include "app/memory_ledger.h"

#include <algorithm>
#include <cassert>
#include <thread>

using fw::network::mqttConnected;
using fw::network::mqttPublish;
using fw::network::mqttRefused;
using fw::network::mqttReconnect;
using Lines = std::vector<std::string>;

#define clientMQTT (*PubSubClient::built)

static uint32_t heapBytes, heapNotes;
void fw::memory::noteMemory(const char *owner, Kind kind, uint32_t bytes)
{
    assert(!strcmp(owner, "MQTT"));
    if (kind == Kind::Heap)
    {
        heapBytes = bytes;
        ++heapNotes;
    }
}

Configuration config;
bool settingsBusy;
static Lines queued, commands;
static size_t replyRoom;
static uint32_t now;

uint32_t millis() { return now; }

String handleATCommand(String command, AtSource source, size_t room)
{
    assert(source == AtSource::Mqtt);
    commands.push_back(command);
    replyRoom = room;
    return ("OK " + command).c_str();
}

bool pkgTxPush(const char *info, size_t length, int delay, uint8_t channel)
{
    assert(!delay && channel == RF_CHANNEL);
    if (length >= sizeof(txQueueType::Info))
        return false;
    queued.emplace_back(info, length);
    return true;
}

static void service(bool linkUp = true) { fw::network::mqttLink.service(linkUp); }

static Lines sent()
{
    Lines lines;
    lines.swap(clientMQTT.log);
    return lines;
}

static const Lines greeting = {"connect 00AB00000001 host 1883 :", "station/out Connected", "subscribe station/in"};

static void allocationFailure()
{
    assert(!clientMQTT.allocated && clientMQTT.getBufferSize() == MQTT_MAX_PACKET_SIZE);
    assert(clientMQTT.resizeAttempts == 1 && !heapBytes);
    mqttReconnect();
    service(false);
    fw::network::mqttLink.parked();
    service(false);
    assert(clientMQTT.resizeAttempts == 1 && !mqttConnected());
    config.en_mqtt = true;
    strcpy(config.mqtt_host, "host");
    strcpy(config.mqtt_topic, "station/out");
    strcpy(config.mqtt_subscribe, "station/in");
    config.mqtt_port = 1883;
    service();
    assert(clientMQTT.resizeAttempts == 2 && !clientMQTT.attempts && !heapBytes);
    assert(!mqttPublish("t", "dropped"));
    clientMQTT.canAllocate = true;
    now += 4999;
    service();
    assert(clientMQTT.resizeAttempts == 2 && !mqttConnected());
    ++now;
    service();
    assert(clientMQTT.resizeAttempts == 3 && mqttConnected() && sent() == greeting);
    assert(heapNotes == 1 && heapBytes == MQTT_MAX_PACKET_SIZE);
    mqttReconnect();
    service();
    assert(clientMQTT.resizeAttempts == 3 && heapNotes == 1 && mqttConnected());
}

static void setup()
{
    fw::network::mqttLink.parked();
    clientMQTT = PubSubClient();
    config = {};
    service(); // Switched off: forgets earlier failures.
    config.en_mqtt = true;
    strcpy(config.mqtt_host, "host");
    strcpy(config.mqtt_topic, "station/out");
    strcpy(config.mqtt_subscribe, "station/in");
    config.mqtt_port = 1883;
}

static void online()
{
    setup();
    service();
    assert(mqttConnected() && sent() == greeting);
}

static void connecting()
{
    setup();
    config.en_mqtt = false;
    service();
    config.en_mqtt = true;
    service(false);
    settingsBusy = true;
    service();
    settingsBusy = false;
    // Without a link nothing is refused.
    assert(!clientMQTT.attempts && !mqttConnected() && !mqttPublish("a", "b") && !mqttRefused());
    service();
    assert(mqttConnected() && sent() == greeting);

    // An edit does not reach into the live connection, a reconnect applies it.
    strcpy(config.mqtt_host, "other");
    strcpy(config.mqtt_user, "user");
    strcpy(config.mqtt_pass, "pass");
    config.mqtt_port = 1884;
    assert(!strcmp(clientMQTT.host, "host"));
    service();
    assert(sent().empty());
    assert(mqttPublish("a", "old"));
    mqttReconnect();
    service();
    assert(sent() == (Lines{"a old", "disconnect", "connect 00AB00000001 other 1884 user:pass", greeting[1], greeting[2]}));
    service();
    assert(sent().empty() && mqttConnected());

    // A command switches it off without asking for a reconnect.
    assert(mqttPublish("a", "old"));
    config.en_mqtt = false;
    service();
    assert(sent() == (Lines{"a old", "disconnect"}) && !mqttConnected());
    service();
    assert(sent().empty());
}

static void sending()
{
    online();
    assert(mqttPublish("t", "one") && mqttPublish("/N0CALL/WEATHER/average", "") && sent().empty());
    service();
    assert(sent() == (Lines{"t one", "/N0CALL/WEATHER/average "}));

    // The queue takes exactly what the client can send.
    const std::string longest(512 - 5 - 2 - 1, 'x');
    assert(mqttPublish("t", longest) && !mqttPublish("tt", longest) && !mqttPublish(longest + "xx", ""));
    service();
    assert(sent() == Lines{"t " + longest});

    // The same for every topic: the queue accepts what the client accepts.
    for (size_t topic = 1; topic < sizeof(config.mqtt_topic); ++topic)
        for (size_t payload = 505 - topic - 1; payload <= 505 - topic + 1; ++payload)
        {
            const std::string name(topic, 't'), text(payload, 'x');
            const bool direct = clientMQTT.publish(name.c_str(), text.c_str());
            const Lines wire = sent();
            assert(mqttPublish(name, text) == direct);
            service();
            assert(sent() == wire);
        }

    // A full queue refuses the newest message and works on afterwards.
    Lines expected;
    for (int i = 0; i < 8; ++i)
    {
        assert(mqttPublish("t", std::to_string(i)));
        expected.push_back("t " + std::to_string(i));
    }
    const uint32_t refused = mqttRefused();
    assert(!mqttPublish("t", "8") && mqttRefused() == refused + 1);
    service();
    assert(sent() == expected && mqttPublish("t", "9"));
    service();
    assert(sent() == Lines{"t 9"});

    // A producer that is as fast as the socket does not hold the task.
    assert(mqttPublish("t", "more"));
    static unsigned added;
    added = 0;
    clientMQTT.onPublish = [] {
        assert(++added < 100);
        mqttPublish("t", "more");
    };
    service();
    clientMQTT.onPublish = nullptr;
    assert(sent().size() == 8);
    service();
    assert(sent() == Lines{"t more"});
}

static void closing()
{
    online();
    Lines expected;
    for (int i = 0; i < 8; ++i)
    {
        assert(mqttPublish("t", std::to_string(i)));
        expected.push_back("t " + std::to_string(i));
    }
    // Seven slots are free during the final write, but the old connection
    // must no longer accept messages. The new one starts with an empty queue.
    static unsigned writes;
    writes = 0;
    const uint32_t refused = mqttRefused();
    clientMQTT.onPublish = [] {
        if (++writes == 8)
        {
            assert(!mqttPublish("t", "late"));
            assert(!mqttConnected());
        }
    };
    mqttReconnect();
    service();
    clientMQTT.onPublish = nullptr;
    expected.push_back("disconnect");
    expected.insert(expected.end(), greeting.begin(), greeting.end());
    assert(writes == 9 && sent() == expected && mqttRefused() == refused);
    assert(mqttConnected() && mqttPublish("t", "new"));
    service();
    assert(sent() == Lines{"t new"});
}

static void losing()
{
    // The socket breaks during the second publish. Nothing of the old
    // connection is sent in the new one.
    online();
    for (const char *text : {"1", "2", "3"})
        assert(mqttPublish("t", text));
    clientMQTT.failAfter = 1;
    clientMQTT.brokerUp = false;
    service();
    assert(sent() == Lines{"t 1"});
    assert(mqttPublish("t", "4")); // The owner has not noticed yet.
    service();
    assert(!mqttConnected() && !mqttPublish("t", "5") && sent().empty());
    clientMQTT.brokerUp = true;
    now += 5000;
    service();
    assert(mqttConnected() && sent() == greeting);
    service();
    assert(sent().empty());

    // A socket that hangs costs one timeout in each pass, also when it closes.
    for (const char *text : {"1", "2", "3", "4"})
        assert(mqttPublish("t", text));
    clientMQTT.stuck = true;
    service();
    assert(clientMQTT.timeouts == 1 && sent().empty());
    clientMQTT.stuck = false;
    service();
    assert(sent() == (Lines{"t 2", "t 3", "t 4"}));
    assert(mqttPublish("t", "1") && mqttPublish("t", "2"));
    clientMQTT.stuck = true;
    config.en_mqtt = false;
    service();
    assert(clientMQTT.timeouts == 2 && sent() == Lines{"disconnect"} && !mqttConnected());
    clientMQTT.stuck = false;
    online();

    // A short loss of the link keeps the connection and the queue.
    assert(mqttPublish("t", "6"));
    service(false);
    assert(mqttConnected() && sent().empty());
    service();
    assert(sent() == Lines{"t 6"});
    assert(mqttPublish("t", "7"));
    clientMQTT.socket = false;
    service(false);
    assert(!mqttConnected() && !mqttPublish("t", "8"));
}

// The task ends while it reads a slot: nothing after the publish runs.
static void deleting(bool parked, bool socketLost)
{
    online();
    assert(mqttPublish("t", "1") && mqttPublish("t", "2") && mqttPublish("t", "3"));
    clientMQTT.killAfter = 1;
    std::thread([] {
        try
        {
            service();
            assert(false);
        }
        catch (Killed)
        {
        }
    }).join();
    assert(sent() == Lines{"t 1"});
    if (parked)
    {
        fw::network::mqttLink.parked();
        assert(!mqttConnected() && !mqttPublish("t", "4"));
    }
    clientMQTT.socket = !socketLost;
    service(); // The next owner.
    now += 5000;
    service();
    const Lines rest = sent();
    Lines expected = socketLost || parked ? greeting : Lines{"t 2", "t 3"};
    if (parked && !socketLost) // The next owner closes the old connection.
        expected.insert(expected.begin(), "disconnect");
    assert(rest == expected);
    for (int i = 0; i < 8; ++i)
        assert(mqttPublish("t", "x"));
    service();
    assert(sent().size() == 8);
}

static void retrying()
{
    using Step = fw::network::MqttSession::Step;
    fw::network::MqttSession session;
    uint32_t now = UINT32_MAX - 20000; // The waits run across the wrap.
    assert(session.next(now, true, true, false) == Step::Connect);
    for (uint32_t wait : {5000, 10000, 20000, 40000, 60000, 60000})
    {
        session.failed(now);
        assert(session.next(now + wait - 1, true, true, false) == Step::None);
        now += wait;
        assert(session.next(now, true, true, false) == Step::Connect);
    }
    // A broker that accepts and hangs up is asked every five seconds.
    session.connected();
    assert(session.next(now, true, true, true) == Step::Serve);
    assert(session.next(now, true, true, false) == Step::None);
    assert(session.next(now + 4999, true, true, false) == Step::None);
    assert(session.next(now + 5000, true, true, false) == Step::Connect);
    // A new link or new settings do not wait.
    for (int cause = 0; cause < 3; ++cause)
    {
        session.failed(now);
        assert(session.next(now, true, true, false) == Step::None);
        if (cause == 2)
            session.restart();
        else
            assert(session.next(now, cause, !cause, false) == Step::None);
        assert(session.next(now, true, true, false) == Step::Connect);
    }

    // With a dead broker the owner stays free between the attempts.
    setup();
    clientMQTT.brokerUp = false;
    for (int i = 0; i < 100; ++i)
        service();
    assert(clientMQTT.attempts == 1);
    clientMQTT.brokerUp = true;
    mqttReconnect();
    service();
    assert(mqttConnected() && sent() == greeting);
}

static void contending()
{
    online();
    constexpr int producers = 3, messages = 2000;
    std::atomic<int> running{producers};
    std::atomic<int> accepted{0};
    std::vector<std::thread> threads;
    for (int id = 0; id < producers; ++id)
        threads.emplace_back([&, id] {
            for (int i = 0; i < messages; ++i)
            {
                const std::string text = std::to_string(i) + std::string(1 + (i * 37 + id) % 400, char('a' + id));
                accepted += mqttPublish(std::string(1, char('A' + id)), text);
                if (i % 512 == 511)
                    mqttReconnect();
                if (i % 7 == 0)
                    std::this_thread::yield();
            }
            --running;
        });
    while (running)
        service();
    for (auto &thread : threads)
        thread.join();
    service();

    int last[producers] = {-1, -1, -1}, received = 0;
    for (const std::string &line : sent())
    {
        const int id = line[0] - 'A';
        if (line[1] != ' ' || id < 0 || id >= producers)
            continue; // Connection messages.
        const int i = std::stoi(line.substr(2));
        assert(line == std::string(1, char('A' + id)) + " " + std::to_string(i) +
                           std::string(1 + (i * 37 + id) % 400, char('a' + id)));
        assert(i > last[id]);
        last[id] = i;
        ++received;
    }
    assert(received && received == accepted);
}

static void receiving()
{
    online();
    const auto receive = [](const std::string &text) {
        clientMQTT.incoming.push_back(text);
        service();
    };
    receive("N0CALL>APE32L:>hello");
    receive("A");
    receive("");
    assert(queued == (Lines{"N0CALL>APE32L:>hello", "A", ""}) && commands.empty());
    receive(std::string(299, 'x'));
    receive(std::string(300, 'x'));
    assert(queued.size() == 4 && queued.back() == std::string(299, 'x'));
    queued.pop_back();

    // Commands are neither run nor sent on the air while they are disabled.
    receive("AT+VER?");
    assert(queued.size() == 3 && commands.empty() && sent().empty());
    config.at_cmd_mqtt = true;
    receive("AT+VER?");
    assert(queued.size() == 3 && commands == Lines{"AT+VER?"});
    assert(sent() == Lines{"station/out OK AT+VER?"} && replyRoom == 512 - 5 - 2 - strlen("station/out"));

    // Answers follow their requests, whatever the queue holds.
    assert(mqttPublish("t", "1") && mqttPublish("t", "2"));
    clientMQTT.incoming = {"AT+A?", "AT+B?"};
    service();
    service();
    assert(sent() == (Lines{"station/out OK AT+A?", "t 1", "t 2", "station/out OK AT+B?"}));

    // The value may be a password: it does not go to the log, neither from the command nor from the answer.
    receive("AT+WIFI0PASS=hidden");
    assert(commands.back() == "AT+WIFI0PASS=hidden" && logged.find("AT+WIFI0PASS") != std::string::npos && logged.find("hidden") == std::string::npos);
}

int main()
{
    allocationFailure();
    connecting();
    sending();
    closing();
    losing();
    retrying();
    for (bool parked : {false, true})
        for (bool socketLost : {false, true})
            deleting(parked, socketLost);
    contending();
    receiving();
    puts("MQTT link passed");
}
