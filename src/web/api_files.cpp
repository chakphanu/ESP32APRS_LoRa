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
#include "core/features.h"
#ifdef SDCARD
#include "storage/sd.h"
#include <SD.h>
#endif

namespace fw::web {
namespace {

constexpr size_t longestName = 255; // of the file systems
constexpr size_t maxBody = 6 * longestName + 64; // Each byte may be escaped.

#ifdef SDCARD
// It may be pulled out while its list is on the way.
bool cardPulled() { return !sdCardMounted; }
#else
bool cardPulled() { return false; }
#endif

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
        if (card && cardPulled())
            return 0;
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

#ifdef SDCARD
// The kind and size of the card, or that it is missing. False without a card reader.
bool describeCard(JsonObject &json, FileList &list)
{
    const uint8_t type = sdCardMounted ? SD.cardType() : CARD_NONE;
    if (type != CARD_NONE)
    {
        json.text("type", type == CARD_MMC ? "MMC" : type == CARD_SD ? "SDSC" : type == CARD_SDHC ? "SDHC/SDXC" : "UNKNOWN");
        json.number("total", SD.cardSize());
        list.directory = SD.open("/");
    }
    else
        json.flag("missing", true);
    return true;
}
#else
bool describeCard(JsonObject &, FileList &) { return false; }
#endif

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
        if (!describeCard(json, *list))
            return sendProblem(request, 404, {"no_card", "This board has no SD card"});
    }
    else
    {
        json.number("total", LITTLEFS.totalBytes());
        json.number("used", LITTLEFS.usedBytes());
        json.real("time_zone", config.timeZone);
        if constexpr (feature::sdCard)
            json.flag("card", true);
        describeRamLog(json);
        list->directory = LITTLEFS.open("/");
    }
    if (!list->begin(json))
        return sendProblem(request, 500, problems::answerTooLong);
    sendList(request, list);
}

#ifdef SDCARD
FileResult removeCardFile(const char *name)
{
    const String file = storagePath(name);
    return file.length() && sdCardMounted && SD.remove(file) ? FileResult::Ok : FileResult::Failed;
}
#else
FileResult removeCardFile(const char *) { return FileResult::Failed; }
#endif

FileResult removeFile(const char *name, bool card)
{
    return card ? removeCardFile(name) : removeStorageFile(name);
}

Problem format(void *, char *, size_t)
{
    const bool good = LITTLEFS.format();
    endFormat();
    return good ? Problem{} : problemOf(FileResult::Failed);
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
    else if (good && feature::logFile && (document["clear_log"] | false))
        clearRamLog();
    else
        return sendProblem(request, 400, problems::notJson);

    if (result != FileResult::Ok)
        return sendProblem(request, statusOf(result), problemOf(result));
    sendJson(request, 200, "{}");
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

#ifdef SDCARD
void sendCardFile(AsyncWebServerRequest *request)
{
    if (sdCardMounted)
        return sendFile(request, SD);
    request->send(404, "text/plain", "No SD card");
}
#else
void sendCardFile(AsyncWebServerRequest *request) { request->send(404, "text/plain", "No SD card"); }
#endif

void handleDownload(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    if (!request->hasArg("card"))
        return storageFormats() ? sendBusy(request) : sendFile(request, LITTLEFS);
    sendCardFile(request);
}

} // namespace

void registerFilesApi(AsyncWebServer &server)
{
    server.on("/api/v1/files", HTTP_GET | HTTP_POST, handleFiles, nullptr, receiveBody<maxBody>);
    server.on("/download", HTTP_GET, handleDownload);
}

} // namespace fw::web
