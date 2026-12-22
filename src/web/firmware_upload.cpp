#include "firmware_upload.h"
#include "app/restart.h"
#include "bus/uart.h"
#include "config.h"
#include <ESPAsyncWebServer.h>
#include <Update.h>

namespace fw::web {
namespace {

// All callbacks run in the AsyncTCP task, so these need no lock.
AsyncWebServerRequest *updateOwner = nullptr;
bool updateDone = false;

bool loggedIn(AsyncWebServerRequest *request)
{
    return request->authenticate(config.http_username, config.http_password);
}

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
        Update.abort();
    updateOwner = nullptr;
}

} // namespace

void handleFirmware(AsyncWebServerRequest *request, const String &filename,
                    size_t index, uint8_t *data, size_t len, bool final)
{
    if (!index)
    {
        const String client = request->client() ? request->client()->remoteIP().toString() : String("-");
        log_d("Update Start: %s from %s\n", filename.c_str(), client.c_str());
        if (!loggedIn(request))
        {
            log_e("Update rejected: client %s is not authenticated", client.c_str());
            return;
        }
        if (updateOwner)
            return;
        if (!Update.begin((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000))
            return printError();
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
    const bool done = updateOwner == request && updateDone;
    release(request);
    AsyncWebServerResponse *response = request->beginResponse(200, "text/html", done
        ? "<h1><strong>Update DONE</strong></h1><br><a href='/'>Return Home</a>"
        : "<h1><strong>Update FAILED</strong></h1><br><a href='/'>Retry?</a>");
    response->addHeader("Connection", "close");
    request->send(response);
}

} // namespace fw::web
