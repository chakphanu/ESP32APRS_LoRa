#include "firmware_online.h"
#include "api_reply.h"
#include "http_get.h"
#include "job.h"
#include "json_body.h"
#include "json_object.h"
#include "login.h"
#include "app/firmware_update.h"
#include "app/power_activity.h"
#include "app/restart.h"
#include "messaging/owner_acts.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <cstdlib>
#include <cstring>

namespace fw::web {
namespace {

// Published by copy_firmware.py.
constexpr char releaseUrl[] = "http://fw.nakhonthai.net/LoRa/version.json";

// Installs what the address has. The reason when it could not, else nullptr.
const char *install(const char *url)
{
    // An image of 2 MB takes a quarter of an hour at 2 KB/s, which a modem may have.
    HttpGet http(15 * 60000, 30000);
    if (!http.begin(url))
        return "The server does not answer";
    if (http.status() != 200)
        return "The server does not have this file";
    if (!Update.begin(http.size() > 0 ? http.size() : UPDATE_SIZE_UNKNOWN))
        return Update.errorString();
    uint8_t part[512];
    size_t size;
    while ((size = http.read(part, sizeof(part))) > 0 && Update.write(part, size) == size)
    {
    }
    if (!Update.hasError() && !http.complete())
    {
        Update.abort();
        return "The download broke off";
    }
    return Update.end(true) ? nullptr : Update.errorString();
}

// startUpdate() has called beginUpdate().
const char *updateFrom(void *argument, char *, size_t)
{
    char *const url = static_cast<char *>(argument);
    const char *const reason = install(url);
    std::free(url);
    if (!reason)
        systemRestart("OTA URL update complete"); // It does not return.
    log_e("OTA URL update failed: %s", reason ? reason : "");
    fw::endUpdate();
    return reason;
}

constexpr size_t longestUrl = 255;
constexpr size_t maxBody = longestUrl + 32;

void startUpdate(AsyncWebServerRequest *request)
{
    const Body body = takeBody(request);
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    if (refuseBody(request, body, maxBody))
        return;
    JsonDocument document;
    const char *const url = deserializeJson(document, body.get(), DeserializationOption::NestingLimit(1)) ? nullptr : document["url"].as<const char *>();
    if (!url || std::strncmp(url, "http://", 7))
        return sendError(request, 400, "{\"error\":\"Send an address that starts with http://\"}");
    // It becomes a line of the request to the server.
    for (const char *c = url; *c; ++c)
        if (*c <= ' ' || *c > '~')
            return sendError(request, 400, "{\"error\":\"The address has a character that is not allowed\"}");
    char *const copy = strdup(url);
    if (!copy)
        return sendBusy(request);
    const fw::UpdateStart start = [] {
        const signed_at::OwnerActs owner;
        return fw::beginUpdate();
    }();
    if (start != fw::UpdateStart::Ok)
    {
        free(copy);
        char text[160];
        snprintf(text, sizeof(text), "{\"error\":\"%s\"}", fw::reasonOf(start));
        return sendError(request, 409, text);
    }
    if (!startJob(request, {updateFrom, copy}))
    {
        fw::endUpdate();
        std::free(copy);
    }
}

constexpr uint32_t releaseLimit = 15000;

const char *readRelease(void *, char *result, size_t capacity)
{
    HttpGet http(releaseLimit, releaseLimit);
    if (!http.begin(releaseUrl) || http.status() != 200)
        return "The server of the firmware does not answer";
    char content[1024];
    size_t length = 0;
    while (const size_t size = http.read(reinterpret_cast<uint8_t *>(content) + length, sizeof(content) - length))
        if ((length += size) == sizeof(content))
            break;
    JsonDocument release;
    if (!http.complete() || deserializeJson(release, content, length))
        return "The server of the firmware sent no version";
    const char *const version = release["version"] | "", *const build = release["build"] | "";
    JsonObject json(result, capacity);
    json.text("version", version);
    json.text("build", build);
    json.text("date", release["date"] | "");
    json.flag("newer", std::strcmp(version, VERSION) || std::strcmp(build, VERSION_BUILD));
    return *version && json.finish() ? nullptr : "The server of the firmware sent no version";
}

// No GET: a page of another web site could start that one.
void checkRelease(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    startJob(request, {readRelease, nullptr, releaseLimit + 1000});
}

} // namespace

void registerOnlineUpdate(AsyncWebServer &server)
{
    server.on("/api/v1/device/release", HTTP_POST, checkRelease);
    server.on("/api/v1/device/update", HTTP_POST, startUpdate, nullptr, receiveBody<maxBody>);
}

} // namespace fw::web
