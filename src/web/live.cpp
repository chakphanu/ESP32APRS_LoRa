#include "live_clients.h"
#include "live_queue.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <ctime>

namespace fw::web {
namespace {

// Of each stream. The device has 16 connections for everything.
constexpr uint16_t maxClients = 4;

LiveQueue queue;

struct Streams
{
    AsyncWebSocket packets{"/ws"}, nmea{"/ws_gnss"};
    AsyncEventSource heard{"/eventHeard"}, chat{"/eventMsg"};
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
        case Live::Heard: streams->heard.send(text.bytes.get(), "lastHeard", millis() / 1000, 1000); break;
        case Live::Chat: streams->chat.send(text.bytes.get(), "chatMsg", time(nullptr), 5000); break;
        }
}

template <Live kind> void onSocket(AsyncWebSocket *server, AsyncWebSocketClient *, AwsEventType type, void *, uint8_t *, size_t)
{
    if (type == WS_EVT_CONNECT)
    {
        queue.join(kind);
        server->cleanupClients(maxClients);
    }
    else if (type == WS_EVT_DISCONNECT)
        queue.leave(kind);
}

template <Live kind> void watch(AsyncEventSource &source)
{
    source.onConnect([](AsyncEventSource *from, AsyncEventSourceClient *) {
        queue.join(kind);
        from->cleanupClients(maxClients);
    });
    source.onDisconnect([](AsyncEventSource *, AsyncEventSourceClient *) { queue.leave(kind); });
    source.onPoll(deliver);
}

} // namespace

bool someoneWatches(Live kind) { return queue.watched(kind); }
void showLive(Live kind, const char *text, size_t length) { queue.add(kind, text, length); }

void registerLive(AsyncWebServer &pages, AsyncWebServer &sockets)
{
    static Streams all;
    streams = &all;
    all.packets.onEvent(onSocket<Live::Packet>);
    all.nmea.onEvent(onSocket<Live::Nmea>);
    all.packets.onPoll(deliver);
    all.nmea.onPoll(deliver);
    watch<Live::Heard>(all.heard);
    watch<Live::Chat>(all.chat);
    pages.addHandler(&all.heard);
    pages.addHandler(&all.chat);
    sockets.addHandler(&all.packets);
    sockets.addHandler(&all.nmea);
}

} // namespace fw::web
