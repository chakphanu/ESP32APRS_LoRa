#include "firmware_upload.h"
#include "app/firmware_update.h"
#include "app/restart.h"
#include "api_reply.h"
#include "login.h"
#include "update_problem.h"
#include "messaging/owner_acts.h"
#include <ESPAsyncWebServer.h>
#include <Update.h>

namespace fw::web {
namespace {

// All callbacks run in the AsyncTCP task, so these need no lock.
AsyncWebServerRequest *updateOwner = nullptr;
bool updateDone = false;
// The last request that was refused or failed, until its answer, and why.
AsyncWebServerRequest *refusedRequest = nullptr;
Problem refusal;
int refusalStatus = 0;

void refuse(AsyncWebServerRequest *request, int status, const Problem &problem)
{
    log_e("Update refused: %s", problem.text);
    refusedRequest = request;
    refusal = problem;
    refusalStatus = status;
    request->onDisconnect([request] {
        if (refusedRequest == request)
            refusedRequest = nullptr;
    });
}

// The connection is closed: after the answer, or because the client is gone.
void release(AsyncWebServerRequest *request)
{
    if (updateOwner != request)
        return;
    updateOwner = nullptr;
    // endUpdate() is left out, so nothing else starts before the restart.
    if (updateDone)
        return systemRestart("firmware update (upload)");
    Update.abort();
    endUpdate();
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
        const UpdateStart start = [] {
            const signed_at::OwnerActs owner;
            return beginUpdate();
        }();
        if (start != UpdateStart::Ok)
            return refuse(request, 409, problemOf(start));
        if (!Update.begin((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000))
        {
            endUpdate();
            return refuse(request, 500, {"update_failed", Update.errorString()});
        }
        updateOwner = request;
        updateDone = false;
        request->onDisconnect([request] { release(request); });
    }
    if (updateOwner != request || updateDone)
        return;
    if (!Update.hasError())
        Update.write(data, len);
    if (!final)
        return;
    updateDone = Update.end(true);
    if (!updateDone)
    {
        updateOwner = nullptr;
        endUpdate();
        return refuse(request, 500, {"update_failed", Update.errorString()});
    }
    log_d("Update Success: %uByte\n", unsigned(index + len));
}

void finishFirmware(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    if (refusedRequest == request)
    {
        refusedRequest = nullptr;
        return sendProblem(request, refusalStatus, refusal);
    }
    if (updateOwner == request && updateDone)
        return sendDone(request, "installed", "The firmware is installed. The device restarts");
    release(request);
    sendProblem(request, 500, {"no_firmware", "No firmware was sent"});
}

} // namespace fw::web
