#include "api_dashboard.h"
#include "api_reply.h"
#include "stations.h"
#include "config.h"
#include "config_persistence.h"
#include "position/ui.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

namespace fw::web {
namespace {

bool copyView(StationView &out)
{
    {
        const settings::Read read;
        if (!read)
            return false;
        out.lora[0] = config.rf.mode == RF_MODE_LoRa;
#ifdef RF2
        out.lora[1] = config.rf1.mode == RF_MODE_LoRa;
#endif
    }
    out.based = position::captureUiBasePosition(out.latitude, out.longitude);
    return true;
}

// The list goes out row by row, so the device never holds more than one of them.
struct List
{
    StationWork work;
    StationView view;
    char text[stationCapacity + 1] = "{\"stations\":[";
    size_t length = std::strlen(text), sent = 0;
    int row = 0;
    bool first = true;

    bool next()
    {
        for (; row < PKGLISTSIZE; ++row)
            if ((length = writeStation(work, row, view, text + !first, stationCapacity)))
            {
                if (!first)
                {
                    text[0] = ',';
                    ++length;
                }
                first = false;
                ++row;
                sent = 0;
                return true;
            }
        // Nothing follows the end.
        length = row++ == PKGLISTSIZE ? 2 : 0;
        std::strcpy(text, "]}");
        sent = 0;
        return length;
    }

    size_t fill(uint8_t *out, size_t capacity)
    {
        size_t used = 0;
        while (used < capacity && (sent < length || next()))
        {
            const size_t count = std::min(capacity - used, length - sent);
            std::memcpy(out + used, text + sent, count);
            used += count;
            sent += count;
        }
        return used;
    }
};

void sendStations(AsyncWebServerRequest *request)
{
    // It lives until the response has sent its last byte.
    const std::shared_ptr<List> list(new (std::nothrow) List);
    if (!list || !copyView(list->view))
        return sendBusy(request);
    AsyncWebServerResponse *response = request->beginChunkedResponse(
        "application/json", [list](uint8_t *out, size_t capacity, size_t) { return list->fill(out, capacity); });
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

void sendStation(AsyncWebServerRequest *request)
{
    const std::unique_ptr<StationWork> work(new (std::nothrow) StationWork);
    const std::shared_ptr<char[]> text(new (std::nothrow) char[stationDetailCapacity]);
    StationView view;
    if (!work || !text || !copyView(view))
        return sendBusy(request);
    const int row = request->hasArg("row") ? request->arg("row").toInt() : -1;
    const size_t length = writeStationDetail(*work, row, view, text.get(), stationDetailCapacity);
    if (!length)
        return sendError(request, 404, "{\"error\":\"This packet is no longer there\"}");
    sendText(request, text, length);
}

} // namespace

void registerStationApi(AsyncWebServer &server)
{
    server.on("/api/v1/stations", HTTP_GET, sendStations);
    server.on("/api/v1/station", HTTP_GET, sendStation);
}

} // namespace fw::web
