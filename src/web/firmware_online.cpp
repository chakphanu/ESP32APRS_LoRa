#include "firmware_online.h"
#include "api_reply.h"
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
#include <WiFi.h>
#include <atomic>
#include <cstdlib>
#include <cstring>

namespace fw::web {
namespace {

// Published by copy_firmware.py.
constexpr char releaseUrl[] = "http://fw.nakhonthai.net/LoRa/version.json";

// Minimal HTTP/1.1 GET client (plain http:// only). HTTPClient always links
// NetworkClientSecure and mbedTLS, about 13 KB of flash.
struct HttpGetClient
{
    WiFiClient client;
    int status = -1;
    long contentLength = -1;
    bool chunked = false;

    bool begin(const char *url, uint32_t timeoutMs = 10000)
    {
        if (url == NULL || strncmp(url, "http://", 7) != 0)
            return false;
        const char *hostStart = url + 7;
        const char *slash = strchr(hostStart, '/');
        size_t hostLen = slash ? (size_t)(slash - hostStart) : strlen(hostStart);
        if (hostLen == 0 || hostLen >= 128)
            return false;

        char hostPort[128];
        memcpy(hostPort, hostStart, hostLen);
        hostPort[hostLen] = '\0';
        const char *path = slash ? slash : "/";

        char host[128];
        strcpy(host, hostPort);
        uint16_t port = 80;
        char *colon = strchr(host, ':');
        if (colon != NULL)
        {
            *colon = '\0';
            port = (uint16_t)atoi(colon + 1);
        }

        client.setTimeout(timeoutMs);
        if (!client.connect(host, port, (int32_t)timeoutMs))
            return false;

        client.printf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: ESP32APRS_LoRa\r\nConnection: close\r\n\r\n", path, hostPort);

        String line = client.readStringUntil('\n');
        if (!line.startsWith("HTTP/"))
            return false;
        int sp = line.indexOf(' ');
        status = (sp > 0) ? line.substring(sp + 1).toInt() : -1;

        String lc;
        while (client.connected() || client.available())
        {
            line = client.readStringUntil('\n');
            if (line.length() == 0 || line == "\r")
                break;
            line.trim();
            lc = line;
            lc.toLowerCase();
            if (lc.startsWith("content-length:"))
                contentLength = lc.substring(15).toInt();
            else if (lc.startsWith("transfer-encoding:") && lc.indexOf("chunked") >= 0)
                chunked = true;
        }
        return true;
    }

    // Reads the next piece of the response body. Returns bytes read, 0 at end.
    int readBody(uint8_t *buf, size_t len)
    {
        if (!chunked)
        {
            if (contentLength >= 0)
            {
                if (bufRead >= contentLength)
                    return 0;
                long left = contentLength - bufRead;
                if ((long)len > left)
                    len = (size_t)left;
            }
            int n = client.readBytes(buf, len);
            if (n <= 0)
                return 0;
            bufRead += n;
            return n;
        }

        if (chunkRemaining == 0)
        {
            client.readStringUntil('\n'); // CRLF that ends the previous chunk
            chunkRemaining = -1;
        }
        if (chunkRemaining < 0)
        {
            String sz = client.readStringUntil('\n');
            sz.trim();
            if (sz.length() == 0)
                return 0;
            chunkRemaining = strtol(sz.c_str(), NULL, 16);
            if (chunkRemaining <= 0)
                return 0;
        }
        if ((long)len > chunkRemaining)
            len = (size_t)chunkRemaining;
        int n = client.readBytes(buf, len);
        if (n <= 0)
            return 0;
        chunkRemaining -= n;
        return n;
    }

    String readAll(size_t maxLen = 8192)
    {
        String out;
        uint8_t buf[128];
        int n;
        while (out.length() < maxLen && (n = readBody(buf, sizeof(buf))) > 0)
            out.concat((const char *)buf, n);
        return out;
    }

    void end() { client.stop(); }

private:
    long bufRead = 0;
    long chunkRemaining = -1;
};

// A fixed text, or nullptr while an update runs and before the first one.
std::atomic<const char *> failure{nullptr};

// Installs what the address has. The reason when it could not, else nullptr.
const char *install(const char *url)
{
    HttpGetClient http;
    if (!http.begin(url, 30000))
        return "The server does not answer";
    const char *reason = nullptr;
    if (http.status != 200)
        reason = "The server does not have this file";
    else if (!Update.begin(http.contentLength > 0 ? http.contentLength : UPDATE_SIZE_UNKNOWN))
        reason = Update.errorString();
    else
    {
        if (http.chunked)
        {
            uint8_t part[512];
            int size;
            while ((size = http.readBody(part, sizeof(part))) > 0 && Update.write(part, size) == size_t(size))
            {
            }
        }
        else
            Update.writeStream(http.client);
        if (!Update.end(true))
            reason = Update.errorString();
    }
    http.end();
    return reason;
}

// startUpdate() has called beginUpdate().
void updateTask(void *parameter)
{
    char *const url = static_cast<char *>(parameter);
    const char *const reason = install(url);
    free(url);
    if (!reason)
        systemRestart("OTA URL update complete"); // It does not return.
    else
        log_e("OTA URL update failed: %s", reason);
    failure = reason;
    fw::endUpdate();
    vTaskDelete(nullptr);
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
    failure = nullptr;
    if (xTaskCreate(updateTask, "ota_url_task", 8192, copy, 5, nullptr) != pdPASS)
    {
        fw::endUpdate();
        free(copy);
        return sendBusy(request);
    }
    sendError(request, 200, "{}");
}

void sendProgress(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    char text[128];
    JsonObject json(text);
    json.flag("running", fw::updateRuns());
    if (const char *const reason = failure)
        json.text("failed", reason);
    json.finish();
    sendError(request, 200, text);
}

void sendRelease(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    HttpGetClient http;
    const bool answers = http.begin(releaseUrl, 5000) && http.status == 200;
    const String payload = answers ? http.readAll() : String();
    http.end();
    if (!answers)
        return sendError(request, 502, "{\"error\":\"The server of the firmware does not answer\"}");
    JsonDocument release;
    if (deserializeJson(release, payload.c_str()))
        return sendError(request, 502, "{\"error\":\"The server of the firmware sent no version\"}");
    const char *const version = release["version"] | "", *const build = release["build"] | "";
    char text[400];
    JsonObject json(text);
    json.text("version", version);
    json.text("build", build);
    json.text("date", release["date"] | "");
    json.flag("newer", std::strcmp(version, VERSION) || std::strcmp(build, VERSION_BUILD));
    if (!json.finish())
        return sendError(request, 502, "{\"error\":\"The server of the firmware sent no version\"}");
    sendError(request, 200, text);
}

} // namespace

void registerOnlineUpdate(AsyncWebServer &server)
{
    server.on("/api/v1/device/release", HTTP_GET, sendRelease);
    server.on("/api/v1/device/update", HTTP_GET, sendProgress);
    server.on("/api/v1/device/update", HTTP_POST, startUpdate, nullptr, receiveBody<maxBody>);
}

} // namespace fw::web
