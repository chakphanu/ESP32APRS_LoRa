#include "api_files.h"
#include "config_files.h"
#include "file_name.h"
#include "job.h"
#include "json_body.h"
#include "json_list.h"
#include "json_object.h"
#include "log_page.h"
#include "login.h"
#include "app/power_activity.h"
#include "config.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <LITTLEFS.h>
#include <cstring>
#include <new>
#ifdef LOG_FILE
#include "storage/log_store.h"
#endif
#ifdef SDCARD
#include "storage/sd.h"
#include <SD.h>
#endif

namespace fw::web {
namespace {

constexpr size_t longestName = 255; // of the file systems
constexpr size_t maxBody = 6 * longestName + 64; // Each byte may be escaped.

struct FileList : JsonList
{
    // A row with the longest name. The start of the answer is shorter.
    static constexpr size_t capacity = 6 * longestName + 96;
    char text[1 + capacity] = "";
    fs::File directory;
    const bool card;

    explicit FileList(bool card) : JsonList(text), card(card) {}

    // The list is the last value of the object.
    bool begin(JsonObject &json)
    {
        constexpr char list[] = ",\"files\":[";
        const size_t length = json.finish();
        if (!length || length - 1 + sizeof(list) > sizeof(text))
            return false;
        std::strcpy(text + length - 1, list);
        return true;
    }

    size_t row(char *out) override
    {
#ifdef SDCARD
        // It may be pulled out while the list is on its way.
        if (card && !sdCardMounted)
            return 0;
#endif
        fs::File file = directory ? directory.openNextFile() : fs::File();
        if (!file)
            return 0;
        const char *name = file.name();
        JsonObject json(out, capacity);
        json.text("name", *name == '/' ? name + 1 : name);
        json.number("time", file.getLastWrite());
        if (file.isDirectory())
            json.flag("directory", true);
        else
            json.number("size", file.size());
        return json.finish();
    }
};

void sendFiles(AsyncWebServerRequest *request)
{
    const bool card = request->hasArg("card");
    const std::shared_ptr<FileList> list(new (std::nothrow) FileList(card));
    if (!list)
        return sendBusy(request);
    JsonObject json(list->text);
    if (!card && storageFormats())
        return sendBusy(request);
    if (card)
    {
#ifdef SDCARD
        const uint8_t type = sdCardMounted ? SD.cardType() : CARD_NONE;
        if (type != CARD_NONE)
        {
            json.text("type", type == CARD_MMC ? "MMC" : type == CARD_SD ? "SDSC" : type == CARD_SDHC ? "SDHC/SDXC" : "UNKNOWN");
            json.number("total", SD.cardSize());
            list->directory = SD.open("/");
        }
        else
            json.flag("missing", true);
#else
        return sendError(request, 404, "{\"error\":\"This board has no SD card\"}");
#endif
    }
    else
    {
        json.number("total", LITTLEFS.totalBytes());
        json.number("used", LITTLEFS.usedBytes());
        json.real("time_zone", config.timeZone);
#ifdef SDCARD
        json.flag("card", true);
#endif
#ifdef LOG_FILE
        describeRamLog(json);
#endif
        list->directory = LITTLEFS.open("/");
    }
    if (!list->begin(json))
        return sendError(request, 500, "{\"error\":\"The answer is too long\"}");
    sendList(request, list);
}

FileResult removeFile(const char *name, bool card)
{
#ifdef SDCARD
    if (card)
    {
        const String file = storagePath(name);
        return file.length() && sdCardMounted && SD.remove(file) ? FileResult::Ok : FileResult::Failed;
    }
#endif
    return card ? FileResult::Failed : removeStorageFile(name);
}

const char *format(void *, char *, size_t)
{
    const bool good = LITTLEFS.format();
    endFormat();
    return good ? nullptr : reasonOf(FileResult::Failed);
}

void changeFiles(AsyncWebServerRequest *request, const Body &body)
{
    if (refuseBody(request, body, maxBody))
        return;
    JsonDocument document;
    const bool good = !deserializeJson(document, body.get(), DeserializationOption::NestingLimit(1));
    FileResult result = FileResult::Ok;
    if (good && document["delete"].is<const char *>())
        result = removeFile(document["delete"], document["card"] | false);
    else if (good && (document["format"] | false))
    {
        result = beginFormat();
        if (result == FileResult::Ok)
        {
            if (!startJob(request, {format}))
                endFormat();
            return;
        }
    }
#ifdef LOG_FILE
    else if (good && (document["clear_log"] | false))
        fw::storage::logStore().clear();
#endif
    else
        return sendError(request, 400, "{\"error\":\"Send the values as JSON\"}");

    char json[128] = "{}";
    if (result != FileResult::Ok)
        snprintf(json, sizeof(json), "{\"error\":\"%s\"}", reasonOf(result));
    sendError(request, statusOf(result), json);
}

void handleFiles(AsyncWebServerRequest *request)
{
    const Body body = takeBody(request);
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    if (request->method() == HTTP_GET)
        sendFiles(request);
    else
        changeFiles(request, body);
}

void sendFile(AsyncWebServerRequest *request, fs::FS &files)
{
    const String file = storagePath(request->arg("FILE"));
    if (!file.length())
        return request->send(404, "text/plain", "File not found");
    // Always as a download, so a file never runs as a page of this device. The
    // library answers 404 for a missing one.
    request->send(files, file, "application/octet-stream", true);
}

void handleDownload(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    if (!request->hasArg("card"))
        return storageFormats() ? sendBusy(request) : sendFile(request, LITTLEFS);
#ifdef SDCARD
    if (sdCardMounted)
        return sendFile(request, SD);
#endif
    request->send(404, "text/plain", "No SD card");
}

} // namespace

void registerFilesApi(AsyncWebServer &server)
{
    server.on("/api/v1/files", HTTP_GET | HTTP_POST, handleFiles, nullptr, receiveBody<maxBody>);
    server.on("/download", HTTP_GET, handleDownload);
}

} // namespace fw::web
