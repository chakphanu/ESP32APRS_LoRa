#include "live_clients.h"
#include "live_queue.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>

namespace fw::web {
namespace {

// Of each stream. The device has 16 connections for everything.
constexpr uint16_t maxClients = 4;
// A silent client gets a ping after the first time, in seconds, and may lose its place to a
// new one after the second, in milliseconds. One that answers keeps it: every web page may
// open a stream, and no other page can push out that of the owner.
constexpr uint16_t pingAfter = 10;
constexpr uint32_t goneAfter = 30000;

LiveQueue queue;

struct Streams
{
    AsyncWebSocket packets{"/ws"}, nmea{"/ws_gnss"};
};
Streams *streams = nullptr;

// Runs in the task of the web server, about twice a second for each live client.
void deliver()
{
    Live kind;
    LiveQueue::Text text;
    while (queue.take(kind, text))
        switch (kind)
        {
        case Live::Packet: streams->packets.textAll(text.bytes.get(), text.length); break;
        case Live::Nmea: streams->nmea.textAll(text.bytes.get(), text.length); break;
        }
}

template <Live kind> void onSocket(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *, uint8_t *, size_t)
{
    if (type == WS_EVT_CONNECT)
    {
        queue.join(kind);
        client->keepAlivePeriod(pingAfter);
        server->cleanupClients(maxClients, goneAfter);
    }
    else if (type == WS_EVT_DISCONNECT)
        queue.leave(kind);
}

} // namespace

bool someoneWatches(Live kind) { return queue.watched(kind); }
void showLive(Live kind, const char *text, size_t length) { queue.add(kind, text, length); }

void registerLive(AsyncWebServer &server)
{
    static Streams all;
    streams = &all;
    all.packets.onEvent(onSocket<Live::Packet>);
    all.nmea.onEvent(onSocket<Live::Nmea>);
    all.packets.onPoll(deliver);
    all.nmea.onPoll(deliver);
    server.addHandler(&all.packets);
    server.addHandler(&all.nmea);
}

} // namespace fw::web
