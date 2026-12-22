#include "live_clients.h"
#include "live_queue.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <cstring>
#include <strings.h>

namespace fw::web {
namespace {

// Of each stream. The device has 16 connections for everything.
constexpr uint16_t maxClients = 4;
// A silent client gets a ping after the first time, in seconds, and may lose its place to a
// new one after the second, in milliseconds. One that answers keeps it, except that a page of
// the device takes the place of a program. Pages of other sites get no stream.
constexpr uint16_t pingAfter = 10;
constexpr uint32_t goneAfter = 30000;

LiveQueue queue;

struct Streams
{
    AsyncWebSocket packets{"/ws"}, nmea{"/ws_gnss"};
};
Streams *streams = nullptr;

const char *originOf(AsyncWebServerRequest *request)
{
    const AsyncWebHeader *header = request->getHeader("Origin");
    return header ? header->value().c_str() : nullptr;
}

// Of "name:port", also when the name is an IPv6 address in brackets.
size_t nameLength(const char *host)
{
    const char *bracket = *host == '[' ? std::strchr(host, ']') : nullptr;
    return bracket ? bracket + 1 - host : std::strcspn(host, ":/");
}

// A browser names the page in Origin. That one came from port 80, so only the names of the
// hosts have to be the same. A program sends none.
bool mayWatch(AsyncWebServerRequest *request)
{
    const char *origin = originOf(request);
    if (!origin)
        return true;
    const char *page = std::strstr(origin, "://"), *host = request->host().c_str();
    if (!page)
        return false;
    page += 3;
    const size_t length = nameLength(page);
    return length && length == nameLength(host) && !strncasecmp(page, host, length);
}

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

template <Live kind> void onSocket(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *, size_t)
{
    if (type == WS_EVT_CONNECT)
    {
        queue.join(kind);
        client->keepAlivePeriod(pingAfter);
        client->rank = originOf(static_cast<AsyncWebServerRequest *>(arg)) ? 1 : 0;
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
    server.addHandler(&all.packets).setFilter(mayWatch);
    server.addHandler(&all.nmea).setFilter(mayWatch);
}

} // namespace fw::web
