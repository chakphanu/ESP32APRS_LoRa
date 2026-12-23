#include "api_dashboard.h"
#include "json_list.h"
#include "stations.h"
#include "config.h"
#include "config/second_radio.h"
#include "config_persistence.h"
#include "position/ui.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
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
        if (const auto *const second = secondRadio(config))
            out.lora[1] = second->mode == RF_MODE_LoRa;
    }
    out.based = position::captureUiBasePosition(out.latitude, out.longitude);
    return true;
}

struct Stations : JsonList
{
    StationWork work;
    StationView view;
    int next = 0;
    char text[1 + stationCapacity] = "{\"stations\":[";

    Stations() : JsonList(text) {}
    size_t row(char *out) override
    {
        while (next < PKGLISTSIZE)
            if (const size_t length = writeStation(work, next++, view, out, stationCapacity))
                return length;
        return 0;
    }
};

void sendStations(AsyncWebServerRequest *request)
{
    const std::shared_ptr<Stations> list(new (std::nothrow) Stations);
    if (!list || !copyView(list->view))
        return sendBusy(request);
    sendList(request, list);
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
        return sendProblem(request, 404, {"packet_gone", "This packet is no longer there"});
    sendText(request, text, length);
}

} // namespace

void registerStationApi(AsyncWebServer &server)
{
    server.on("/api/v1/stations", HTTP_GET, sendStations);
    server.on("/api/v1/station", HTTP_GET, sendStation);
}

} // namespace fw::web
