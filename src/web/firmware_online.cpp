#include "firmware_online.h"
#include "api_reply.h"
#include "http_get.h"
#include "job.h"
#include "json_body.h"
#include "json_object.h"
#include "login.h"
#include "update_problem.h"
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

// Installs what the address has. Nothing in the answer means that it did.
Problem install(const char *url)
{
    // An image of 2 MB takes a quarter of an hour at 2 KB/s, which a modem may have.
    HttpGet http(15 * 60000, 30000);
    if (!http.begin(url))
        return {"server_silent", "The server does not answer"};
    if (http.status() != 200)
        return {"no_file", "The server does not have this file"};
    if (!Update.begin(http.size() > 0 ? http.size() : UPDATE_SIZE_UNKNOWN))
        return {"update_failed", Update.errorString()};
    uint8_t part[512];
    size_t size;
    while ((size = http.read(part, sizeof(part))) > 0 && Update.write(part, size) == size)
    {
    }
    if (!Update.hasError() && !http.complete())
    {
        Update.abort();
        return {"download_broken", "The download broke off"};
    }
    return Update.end(true) ? Problem{} : Problem{"update_failed", Update.errorString()};
}

// startUpdate() has called beginUpdate().
Problem updateFrom(void *argument, char *, size_t)
{
    char *const url = static_cast<char *>(argument);
    const Problem problem = install(url);
    std::free(url);
    if (!problem)
        systemRestart("firmware update (online)"); // It does not return.
    log_e("OTA URL update failed: %s", problem ? problem.text : "");
    fw::endUpdate();
    return problem;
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
        return sendProblem(request, 400, {"bad_address", "Send an address that starts with http://"});
    // It becomes a line of the request to the server.
    for (const char *c = url; *c; ++c)
        if (*c <= ' ' || *c > '~')
            return sendProblem(request, 400, {"bad_address_text", "The address has a character that is not allowed"});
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
        return sendProblem(request, 409, problemOf(start));
    }
    if (!startJob(request, {updateFrom, copy}))
    {
        fw::endUpdate();
        std::free(copy);
    }
}

constexpr uint32_t releaseLimit = 15000;

// 0.10 comes after 0.9, and 0.9b after 0.9a. A part that is not there counts as 0.
bool isNewer(const char *version, const char *build)
{
    const char *own = VERSION;
    while (*version || *own)
    {
        char *end, *ownEnd;
        const unsigned long part = std::strtoul(version, &end, 10), ownPart = std::strtoul(own, &ownEnd, 10);
        if (part != ownPart)
            return part > ownPart;
        version = *end == '.' ? end + 1 : "";
        own = *ownEnd == '.' ? ownEnd + 1 : "";
    }
    return std::strcmp(build, VERSION_BUILD) > 0;
}

Problem readRelease(void *, char *result, size_t capacity)
{
    HttpGet http(releaseLimit, releaseLimit);
    if (!http.begin(releaseUrl) || http.status() != 200)
        return {"release_silent", "The server of the firmware does not answer"};
    char content[1024];
    size_t length = 0;
    while (const size_t size = http.read(reinterpret_cast<uint8_t *>(content) + length, sizeof(content) - length))
        if ((length += size) == sizeof(content))
            break;
    JsonDocument release;
    constexpr Problem noVersion{"no_version", "The server of the firmware sent no version"};
    if (!http.complete() || deserializeJson(release, content, length))
        return noVersion;
    const char *const version = release["version"] | "", *const build = release["build"] | "";
    JsonObject json(result, capacity);
    json.text("version", version);
    json.text("build", build);
    json.text("date", release["date"] | "");
    json.flag("newer", isNewer(version, build));
    return *version && json.finish() ? Problem{} : noVersion;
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
