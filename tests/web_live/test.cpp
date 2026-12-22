// The live streams through the real web server library. One thread stands for the task
// of the web server, which owns the clients. The others hand over texts as taskAPRS, the
// GNSS task and the network task do.
#include "app/task_mutex.h"
#include "live_clients.h"
#include "web/live.h"
#include <ESPAsyncWebServer.h>
#include <atomic>
#include <iostream>
#include <random>
#include <thread>

using fw::web::Live;
using fw::web::showLive;
using fw::web::someoneWatches;

static int webTask;
void *pxCurrentTCB = &webTask;
bool checkBasicAuthentication(const char *, const char *, const char *) { return false; }
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return ""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

static AsyncServer *server;
static std::string &output = AsyncClient::output;

static AsyncClient *open(Live kind)
{
    static const char *const paths[] = {"/ws", "/ws_gnss"};
    std::string text = std::string("GET ") + paths[int(kind)] + " HTTP/1.1\r\nHost: a\r\n" +
                       "Upgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: a\r\n\r\n";
    auto *client = new AsyncClient;
    server->accept(server->owner, client);
    client->receive(&text[0], text.size());
    client->acknowledge(); // The library makes the live client when the answer has arrived.
    return client;
}
static void show(Live kind, const std::string &text) { showLive(kind, text.data(), text.size()); }
static bool sent(const std::string &part) { return output.find(part) != std::string::npos; }

static void testStreams()
{
    for (const Live kind : {Live::Packet, Live::Nmea})
    {
        assert(!someoneWatches(kind));
        show(kind, "missed");
        auto *client = open(kind), *second = open(kind);
        assert(someoneWatches(kind) && AsyncClient::alive == 2);
        output.clear();
        client->poll();
        assert(output.empty());
        show(kind, "one\n");
        show(kind, "two\n");
        assert(output.empty()); // only the task of the server sends
        client->poll();
        client->acknowledge();
        second->acknowledge();
        assert(sent("two") && sent("one") && !sent("missed"));
        if (kind == Live::Nmea)
            assert(sent("one\ntwo\n"));
        output.clear();
        second->poll();
        assert(output.empty());
        // The next client does not get what nobody has seen.
        show(kind, "late\n");
        client->close();
        assert(someoneWatches(kind));
        second->close();
        assert(!someoneWatches(kind) && !AsyncClient::alive);
        client = open(kind);
        output.clear();
        client->poll();
        assert(output.empty());
        client->close();
    }
}

static void testBounds()
{
    auto *client = open(Live::Packet);
    output.clear();
    for (int i = 10; i < 30; ++i)
        show(Live::Packet, "packet" + std::to_string(i));
    for (int i = 0; i < 20; ++i)
        client->poll(), client->acknowledge();
    assert(!sent("packet21") && sent("packet22") && output.find("packet28") < output.find("packet29"));
    client->close();

    client = open(Live::Nmea);
    output.clear();
    for (int i = 0; i < 100; ++i)
        show(Live::Nmea, std::string(98, 'x') + "\r\n");
    show(Live::Nmea, std::string(5000, 'y'));
    client->poll();
    client->acknowledge();
    // Whole lines only.
    assert(std::count(output.begin(), output.end(), 'x') == 98 * 40 && !sent("y"));
    show(Live::Nmea, std::string(5000, 'y'));
    client->poll();
    assert(!sent("y"));
    client->close();
    assert(!AsyncClient::alive);
}

// The fifth client of a stream has to go again while the others answer.
static void testFullStream()
{
    for (const Live kind : {Live::Packet, Live::Nmea})
    {
        std::vector<AsyncClient *> clients;
        for (int i = 0; i < 4; ++i)
            clients.push_back(open(kind));
        for (int second = 0; second < 90; ++second)
        {
            testTime += 1000;
            for (AsyncClient *client : clients)
            {
                client->poll();
                client->acknowledge();
            }
        }
        output.clear();
        AsyncClient *fifth = open(kind);
        assert(sent("\x88\x02\x03\xf5")); // "Try again later"
        fifth->acknowledge();
        assert(AsyncClient::alive == 4);
        output.clear();
        show(kind, "still here");
        for (AsyncClient *client : clients)
        {
            client->poll();
            client->acknowledge();
        }
        size_t count = 0;
        for (size_t at = 0; (at = output.find("still here", at)) != std::string::npos; ++at)
            ++count;
        assert(count == 4);
        // The third one has gone without a word. Its place is free, and only that one.
        for (int second = 0; second < 30; ++second)
        {
            testTime += 1000;
            for (AsyncClient *client : clients)
            {
                client->poll();
                if (client != clients[2])
                    client->acknowledge();
            }
        }
        output.clear();
        fifth = open(kind);
        assert(!sent("\x03\xf5"));
        clients[2]->acknowledge(); // the ping
        clients[2]->acknowledge(); // the close
        clients[2] = fifth;
        assert(AsyncClient::alive == 4);
        for (AsyncClient *client : clients)
            client->close();
        assert(!AsyncClient::alive && !someoneWatches(kind));
    }
}

// The fifth client of a stream takes the place of the oldest one that is silent.
static void testManyClients()
{
    for (const Live kind : {Live::Packet, Live::Nmea})
    {
        std::vector<AsyncClient *> clients;
        for (int i = 0; i < 9; ++i)
        {
            testTime += 30000;
            clients.push_back(open(kind));
            if (clients.size() <= 4)
                continue;
            // A WebSocket ends when the answer to its close frame has arrived.
            clients.front()->acknowledge();
            clients.erase(clients.begin());
            assert(AsyncClient::alive == 4);
        }
        output.clear();
        show(kind, "still here");
        clients.back()->poll();
        assert(sent("still here"));
        for (AsyncClient *client : clients)
            client->close();
        assert(!AsyncClient::alive && !someoneWatches(kind));
    }
}

static void testClientsComeAndGo()
{
    std::atomic<bool> done{false};
    std::vector<std::thread> tasks;
    for (const Live kind : {Live::Packet, Live::Nmea})
        tasks.emplace_back([&done, kind] {
            for (unsigned i = 0; !done; ++i)
            {
                if (someoneWatches(kind))
                    show(kind, std::string(1 + i % 90, 'a' + int(kind)) + "\n");
                std::this_thread::sleep_for(std::chrono::microseconds(20));
            }
        });
    std::mt19937 random(1);
    std::vector<AsyncClient *> clients;
    size_t bytes = 0;
    for (int i = 0; i < 10000; ++i)
    {
        output.clear();
        const unsigned n = random() % 8;
        if (n < 2 && clients.size() < 4)
            clients.push_back(open(Live(random() % 2)));
        else if (n == 2 && !clients.empty())
        {
            const size_t at = random() % clients.size();
            clients[at]->close();
            clients.erase(clients.begin() + at);
        }
        else
            for (AsyncClient *client : clients)
            {
                client->poll();
                if (n & 1)
                    client->acknowledge();
            }
        assert(AsyncClient::alive == clients.size());
        bytes += output.size();
    }
    done = true;
    for (std::thread &one : tasks)
        one.join();
    for (AsyncClient *client : clients)
        client->close();
    assert(!AsyncClient::alive && bytes > 10000);
}

int main()
{
    auto &streams = *new AsyncWebServer(81);
    server = AsyncServer::last;
    fw::web::registerLive(streams);
    streams.begin();
    testStreams();
    testBounds();
    testFullStream();
    testManyClients();
    testClientsComeAndGo();
    std::cout << "Live streams passed\n";
}
