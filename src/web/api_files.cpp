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
#include "storage/flash_gate.h"
#include "storage/volume.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <LITTLEFS.h>
#include <WebResponseImpl.h>
#include <cstring>
#include <new>
#include "core/features.h"

namespace fw::web {
namespace {

constexpr size_t longestName = 255; // of the file systems
constexpr size_t maxBody = 6 * longestName + 64; // Each byte may be escaped.

// It may be pulled out while its list is on the way.
bool cardPulled()
{
    const storage::Volume *const card = storage::cardReader();
    return card && !card->files();
}

struct FileList : JsonList
{
    // A row with the longest name. The start of the answer is shorter.
    static constexpr size_t capacity = 6 * longestName + 96;
    char text[1 + capacity] = "";
    const storage::FlashUse use; // In front of the directory, so that it outlasts it.
    fs::File directory;
    const bool card;

    explicit FileList(bool card) : JsonList(text), use(!card), card(card) {}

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

// The kind and size of the card, or that it is missing. False without a card reader.
bool describeCard(JsonObject &json, FileList &list)
{
    const storage::Volume *const card = storage::cardReader();
    if (!card)
        return false;
    // Taken once: loopTask may unmount the card meanwhile.
    fs::FS *const files = card->files();
    const char *const kind = files ? card->kind() : nullptr;
    if (kind)
    {
        json.text("type", kind);
        json.number("total", card->total());
        list.directory = files->open("/");
    }
    else
        json.flag("missing", true);
    return true;
}

void sendFiles(AsyncWebServerRequest *request)
{
    const bool card = request->hasArg("card");
    const std::shared_ptr<FileList> list(new (std::nothrow) FileList(card));
    if (!list)
        return sendBusy(request);
    JsonObject json(list->text);
    if (!card && !list->use)
        return sendBusy(request);
    if (card)
    {
        if (!describeCard(json, *list))
            return sendProblem(request, 404, {"no_card", "This board has no SD card"});
    }
    else
    {
        const storage::Volume &flash = storage::internalVolume;
        json.number("total", flash.total());
        json.number("used", flash.used());
        json.real("time_zone", config.timeZone);
        if (storage::cardReader())
            json.flag("card", true);
        if constexpr (feature::logFile)
            describeRamLog(json);
        list->directory = flash.files()->open("/");
    }
    if (!list->begin(json))
        return sendProblem(request, 500, problems::answerTooLong);
    sendList(request, list);
}

FileResult removeCardFile(const char *name)
{
    const storage::Volume *const card = storage::cardReader();
    fs::FS *const files = card ? card->files() : nullptr;
    const String file = storagePath(name);
    return files && file.length() && files->remove(file) ? FileResult::Ok : FileResult::Failed;
}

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

// True when the body asks for it and this build has the log.
bool clearedLog(const JsonDocument &document)
{
    if constexpr (feature::logFile)
        if (document["clear_log"] | false)
        {
            clearRamLog();
            return true;
        }
    return false;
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
    else if (!good || !clearedLog(document))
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

// A base in front of the response, so that the lease is given back after the response has
// closed its File: with the request, however that ends.
struct DownloadUse
{
    const storage::FlashUse use;
};
struct FlashDownload : private DownloadUse, public AsyncFileResponse
{
    FlashDownload(storage::FlashUse &&use, fs::FS &files, const String &file)
        : DownloadUse{std::move(use)}, AsyncFileResponse(files, file, "application/octet-stream", true)
    {
    }
};

void sendFlashFile(AsyncWebServerRequest *request)
{
    storage::FlashUse use;
    if (!use)
        return sendBusy(request);
    fs::FS &files = *storage::internalVolume.files();
    const String file = storagePath(request->arg("FILE"));
    if (!file.length() || !files.exists(file))
        return request->send(404, "text/plain", "File not found");
    AsyncWebServerResponse *const response = new (std::nothrow) FlashDownload(std::move(use), files, file);
    if (!response)
        return sendBusy(request);
    request->send(response);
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

void sendCardFile(AsyncWebServerRequest *request)
{
    const storage::Volume *const card = storage::cardReader();
    if (fs::FS *const files = card ? card->files() : nullptr)
        return sendFile(request, *files);
    request->send(404, "text/plain", "No SD card");
}

void handleDownload(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    if (!request->hasArg("card"))
        return sendFlashFile(request);
    sendCardFile(request);
}

} // namespace

void registerFilesApi(AsyncWebServer &server)
{
    server.on("/api/v1/files", HTTP_GET | HTTP_POST, handleFiles, nullptr, receiveBody<maxBody>);
    server.on("/download", HTTP_GET, handleDownload);
}

} // namespace fw::web
