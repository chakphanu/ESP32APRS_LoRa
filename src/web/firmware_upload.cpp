#include "firmware_upload.h"
#include "app/firmware_update.h"
#include "app/restart.h"
#include "bus/uart.h"
#include "login.h"
#include <ESPAsyncWebServer.h>
#include <Update.h>

namespace fw::web {
namespace {

// All callbacks run in the AsyncTCP task, so these need no lock.
AsyncWebServerRequest *updateOwner = nullptr;
bool updateDone = false;
// The last request that was refused, until its answer, and why.
AsyncWebServerRequest *refusedRequest = nullptr;
UpdateStart refusal = UpdateStart::Ok;

void printError()
{
    if (auto *console = fw::bus::consoleStream())
        Update.printError(*console);
}

void release(AsyncWebServerRequest *request)
{
    if (updateOwner != request)
        return;
    if (!updateDone)
    {
        Update.abort();
        endUpdate();
    }
    updateOwner = nullptr;
}

} // namespace

void handleFirmware(AsyncWebServerRequest *request, const String &filename,
                    size_t index, uint8_t *data, size_t len, bool final)
{
    if (!index)
    {
        if (refusedRequest == request)
            refusedRequest = nullptr;
        const String client = request->client() ? request->client()->remoteIP().toString() : String("-");
        log_d("Update Start: %s from %s\n", filename.c_str(), client.c_str());
        if (!loggedIn(request))
        {
            log_e("Update rejected: client %s is not authenticated", client.c_str());
            return;
        }
        if (updateOwner == request)
            return;
        refusal = beginUpdate();
        if (refusal != UpdateStart::Ok)
        {
            refusedRequest = request;
            request->onDisconnect([request] {
                if (refusedRequest == request)
                    refusedRequest = nullptr;
            });
            return;
        }
        if (!Update.begin((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000))
        {
            endUpdate();
            return printError();
        }
        updateOwner = request;
        updateDone = false;
        request->onDisconnect([request] { release(request); });
    }
    if (updateOwner != request || updateDone)
        return;
    if (!Update.hasError() && Update.write(data, len) != len)
        printError();
    if (!final)
        return;
    updateDone = Update.end(true);
    if (!updateDone)
    {
        updateOwner = nullptr;
        endUpdate();
        return printError();
    }
    log_d("Update Success: %uByte\n", unsigned(index + len));
    delay(1000);
    systemRestart("OTA upload complete");
}

void finishFirmware(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return request->requestAuthentication();
    if (refusedRequest == request)
    {
        refusedRequest = nullptr;
        return request->send(409, "text/plain", reasonOf(refusal));
    }
    const bool done = updateOwner == request && updateDone;
    release(request);
    AsyncWebServerResponse *response = request->beginResponse(200, "text/html", done
        ? "<h1><strong>Update DONE</strong></h1><br><a href='/'>Return Home</a>"
        : "<h1><strong>Update FAILED</strong></h1><br><a href='/'>Retry?</a>");
    response->addHeader("Connection", "close");
    request->send(response);
}

} // namespace fw::web
