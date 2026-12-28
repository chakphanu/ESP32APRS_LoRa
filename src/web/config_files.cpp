#include "config_files.h"
#include "api_reply.h"
#include "config.h"
#include "config_paths.h"
#include "config_persistence.h"
#include "file_name.h"
#include "login.h"
#include "messaging/owner_acts.h"
#include "storage/flash_gate.h"
#include <ESPAsyncWebServer.h>
#include <LITTLEFS.h>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <new>
#include <type_traits>

extern fs::LITTLEFSFS LITTLEFS;

namespace fw::web {
namespace {

constexpr char uploadStageFile[] = "/cfg-upload.tmp";

// The upload, request completion, disconnect, delete and format callbacks
// all run in the AsyncTCP service task. Only that task accesses this owner.
AsyncWebServerRequest *configUploadOwner = nullptr;
// Uploads with an open file. A format must not take it away from them.
unsigned openUploads = 0;
// Taken by the same task. The job of the format gives it back.
storage::FlashClaim formatClaim;

enum class UploadStatus { Idle, Receiving, Ready, Done, Busy, OnTrial, Failed, Reserved, NotSettings };
struct UploadState
{
    const char *target = nullptr;
    size_t size = 0;
    bool open = false; // Counted in openUploads.
    UploadStatus status = UploadStatus::Idle;
    bool switchedOff = false; // The commands of messages, which were on in the file or in the device.
};
static_assert(std::is_trivially_destructible<UploadState>::value,
              "The request frees its temporary object without calling a destructor");

const char *configPath(const String &file)
{
    for (const char *path : {config_paths::primaryFile, config_paths::backupFile,
                             config_paths::saveStageFile, uploadStageFile})
        if (file == path)
            return path;
    return nullptr;
}

// A request has this state only after its login was accepted.
UploadState *uploadState(AsyncWebServerRequest *request)
{
    return static_cast<UploadState *>(request->_tempObject);
}

void closeUpload(AsyncWebServerRequest *request)
{
    request->_tempFile.close();
    UploadState *const state = uploadState(request);
    if (state && state->open)
    {
        state->open = false;
        --openUploads;
    }
}

void cleanupUpload(AsyncWebServerRequest *request)
{
    closeUpload(request);
    if (configUploadOwner == request)
    {
        LITTLEFS.remove(uploadStageFile);
        configUploadOwner = nullptr;
    }
}

void failUpload(AsyncWebServerRequest *request, UploadState &state, UploadStatus status)
{
    state.status = status;
    cleanupUpload(request);
}

// A start uses the backup when the main file is missing or damaged, and an upload may be
// both. Nobody may find commands of strangers switched on again after that.
bool switchOffBackup(const char *target)
{
    bool wasOn;
    return target == config_paths::backupFile || !LITTLEFS.exists(config_paths::backupFile) ||
           switchOffMessageCommands(config_paths::backupFile, wasOn) != FileCheck::Failed;
}

// The settings in use still have the mode from before the upload, and a later save would
// write it over the new file. True if it was on.
bool switchOffInUse()
{
    settings::Edit edit;
    const bool wasOn = config.message_commands != CommandMode::Off;
    config.message_commands = CommandMode::Off;
    return wasOn;
}

void publishUpload(AsyncWebServerRequest *request, UploadState &state)
{
    // Verify the size after closing, including buffered writes whose failure
    // might not have been visible in the write count.
    File staged = LITTLEFS.open(uploadStageFile, FILE_READ);
    const bool complete = staged && state.size != 0 && staged.size() == state.size;
    staged.close();
    const FileCheck check = complete ? switchOffMessageCommands(uploadStageFile, state.switchedOff) : FileCheck::Failed;
    if (check != FileCheck::Good)
        return failUpload(request, state, check == FileCheck::NotSettings ? UploadStatus::NotSettings : UploadStatus::Failed);

    {
        const signed_at::OwnerActs owner;
        const settings::Pause pause;
        if (!pause)
            state.status = UploadStatus::Busy;
        else if (settings::savesLocked())
            state.status = UploadStatus::OnTrial;
        else if (switchOffBackup(state.target) && LITTLEFS.rename(uploadStageFile, state.target))
        {
            state.status = UploadStatus::Done;
            state.switchedOff |= switchOffInUse();
            configUploadOwner = nullptr;
            return;
        }
        else
            state.status = UploadStatus::Failed;
    }
    cleanupUpload(request);
}

// With both settings files gone there are no absent keys left to take over, and
// a save that waits for them would fail until the next restart.
void forgetAbsentKeys()
{
    if (LITTLEFS.exists(config_paths::primaryFile) || LITTLEFS.exists(config_paths::backupFile))
        return;
    settings::Edit edit;
    if (edit)
        config.keep_absent_keys = false;
}

} // namespace

FileResult removeStorageFile(const String &name)
{
    const String file = storagePath(name);
    if (!file.length())
        return FileResult::Failed;
    const storage::FlashUse flash;
    if (!flash)
        return FileResult::Busy;
    const char *path = configPath(file);
    if (!path)
        return LITTLEFS.remove(file) ? FileResult::Ok : FileResult::Failed;
    if (configUploadOwner)
        return FileResult::Busy;
    const signed_at::OwnerActs owner;
    const settings::Pause pause;
    if (!pause)
        return FileResult::Busy;
    if (settings::savesLocked())
        return FileResult::OnTrial;
    if (!LITTLEFS.remove(path))
        return FileResult::Failed;
    forgetAbsentKeys();
    return FileResult::Ok;
}

FileResult beginFormat()
{
    if (configUploadOwner || openUploads || storage::flashFormats())
        return FileResult::Busy;
    const signed_at::OwnerActs owner;
    if (!settings::pauseIfIdle())
        return FileResult::Busy;
    if (settings::savesLocked())
    {
        settings::resume();
        return FileResult::OnTrial;
    }
    // Last, and without waiting: a download, a list or a row of the log may be at work.
    formatClaim = storage::FlashClaim::take();
    if (!formatClaim)
    {
        settings::resume();
        return FileResult::Busy;
    }
    return FileResult::Ok;
}

void endFormat()
{
    forgetAbsentKeys();
    formatClaim.release();
    settings::resume();
}

Problem problemOf(FileResult result)
{
    switch (result)
    {
    case FileResult::Busy: return {"settings_busy", "Configuration busy, please retry"};
    case FileResult::OnTrial: return problems::onTrial;
    default: return {"storage_failed", "The device could not do it"};
    }
}

int statusOf(FileResult result)
{
    return result == FileResult::Ok ? 200 : result == FileResult::Busy ? 503 : result == FileResult::OnTrial ? 409 : 500;
}

void handleUpload(AsyncWebServerRequest *request, const String &filename,
                  size_t index, uint8_t *data, size_t len, bool final)
{
    auto *state = uploadState(request);
    if (!state)
    {
        // Without a state no chunk of this request reaches the file system.
        if (index != 0 || !loggedIn(request))
            return;
        void *storage = std::malloc(sizeof(UploadState));
        if (!storage)
            return;
        state = new (storage) UploadState;
        request->_tempObject = state;
        request->onDisconnect([request] { cleanupUpload(request); });
    }

    if (state->status == UploadStatus::Busy || state->status == UploadStatus::OnTrial || state->status == UploadStatus::Failed ||
        state->status == UploadStatus::Reserved)
        return;
    const String file = storagePath(filename);
    if (!file.length())
        return failUpload(request, *state, UploadStatus::Failed);

    if (index == 0)
    {
        if (storage::flashFormats())
            return failUpload(request, *state, UploadStatus::Busy);
        if (state->status != UploadStatus::Idle && state->status != UploadStatus::Done)
            return failUpload(request, *state, UploadStatus::Failed);
        state->target = configPath(file);
        if (state->target == config_paths::saveStageFile || state->target == uploadStageFile)
            return failUpload(request, *state, UploadStatus::Reserved);

        if (state->target)
        {
            if (configUploadOwner)
                return failUpload(request, *state, UploadStatus::Busy);
            configUploadOwner = request;
            request->_tempFile = LITTLEFS.open(uploadStageFile, FILE_WRITE);
        }
        else
            request->_tempFile = LITTLEFS.open(file, FILE_WRITE);
        if (!request->_tempFile)
            return failUpload(request, *state, UploadStatus::Failed);
        state->open = true;
        ++openUploads;
        state->status = UploadStatus::Receiving;
        state->size = 0;
    }
    if (state->status != UploadStatus::Receiving || index != state->size)
        return failUpload(request, *state, UploadStatus::Failed);

    // Preserve the existing space check for ordinary files. The staged config
    // uses the write result and verifies the file length before publication.
    const bool enoughSpace = state->target || len < (LITTLEFS.totalBytes() - LITTLEFS.usedBytes());
    if (len != 0 && (!enoughSpace || request->_tempFile.write(data, len) != len))
    {
        failUpload(request, *state, UploadStatus::Failed);
        if (!state->target)
            LITTLEFS.remove(file);
        return;
    }
    state->size += len;
    if (final)
    {
        request->_tempFile.flush();
        closeUpload(request);
        state->status = state->target ? UploadStatus::Ready : UploadStatus::Done;
    }
}

void finishUpload(AsyncWebServerRequest *request)
{
    auto *state = uploadState(request);
    if (!state && !loggedIn(request))
        return askLogin(request);
    if (state && state->status == UploadStatus::Ready)
        publishUpload(request, *state);
    else
        cleanupUpload(request);

    if (state && state->status == UploadStatus::Done)
    {
        if (state->switchedOff)
            sendDone(request, "uploaded_commands_off", "File uploaded successfully! Commands by APRS message are off now, in the file and in the device. Load the new settings first, and then switch them on again on the page Signed commands.");
        else
            sendDone(request, "uploaded", "File uploaded successfully!");
    }
    else if (state && (state->status == UploadStatus::Busy || state->status == UploadStatus::OnTrial))
    {
        const FileResult result = state->status == UploadStatus::Busy ? FileResult::Busy : FileResult::OnTrial;
        sendProblem(request, statusOf(result), problemOf(result));
    }
    else if (state && state->status == UploadStatus::Reserved)
        sendProblem(request, 409, {"file_reserved", "File reserved for configuration staging"});
    else if (state && state->status == UploadStatus::NotSettings)
        sendProblem(request, 400, {"not_settings", "This is not a settings file of this device. Nothing has changed"});
    else
        sendProblem(request, 500, {"upload_failed", "File upload failed"});
}

} // namespace fw::web
