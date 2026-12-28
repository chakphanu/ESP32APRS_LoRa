#include "ESPAsyncWebServer.h"
#include "config.h"
#include "config_persistence.h"
#include "storage/flash_gate.h"
#include "../../src/messaging/owner_acts.h"
#include "../../src/config/save_slot.h"
#include <cassert>
#include <cstdio>
#include <memory>

fs::LITTLEFSFS LITTLEFS;
Configuration config{"user", "password", fw::CommandMode::Off};
static bool checkWorks = true, backupWorks = true;
FileCheck switchOffMessageCommands(const char *path, bool &wasOn)
{
    String &file = LITTLEFS.files.at(path);
    const size_t at = file.find("true");
    wasOn = at != String::npos;
    if (wasOn)
        file.replace(at, 4, "false");
    if (file.find("no settings") != String::npos)
        return FileCheck::NotSettings;
    return checkWorks && (backupWorks || String(path) != "/last.cfg") ? FileCheck::Good : FileCheck::Failed;
}

static fw::settings::SaveSlot<int> slot;
namespace fw::settings {
bool pauseIfIdle() { return slot.pauseIfIdle(); }
bool resume() { return slot.resume(); }
static bool locked = false;
static bool plainTrial = false; // Ends when the owner acts.
bool savesLocked() { return locked || plainTrial; }
static bool editing = false;
Edit::Edit() : locked_(true)
{
    assert(!editing);
    editing = true;
}
Edit::~Edit() { editing = false; }
}
static bool ownerActs = false;
fw::signed_at::OwnerActs::OwnerActs()
{
    assert(!ownerActs);
    ownerActs = true;
    fw::settings::plainTrial = false;
}
fw::signed_at::OwnerActs::~OwnerActs() { ownerActs = false; }

#include "config_files.h"
#include "login.h"

// The check itself is in tests/web_login.
bool fw::web::loggedIn(AsyncWebServerRequest *request) { return request->authenticate(config.http_username, config.http_password); }
void fw::web::askLogin(AsyncWebServerRequest *request) { request->requestAuthentication(); }

using fw::web::FileResult;
using fw::web::removeStorageFile;

static MockServer async_server;

// As the job of the files API does it.
static FileResult formatStorage()
{
    const FileResult begun = fw::web::beginFormat();
    if (begun != FileResult::Ok)
        return begun;
    assert(fw::storage::flashFormats() && !ownerActs);
    const bool good = LITTLEFS.format();
    fw::web::endFormat();
    return good ? FileResult::Ok : FileResult::Failed;
}
static const String primary = "/default.cfg";
static const String backup = "/last.cfg";
static const String stage = "/last.tmp";
static const String oldValue = "{\"old\":1}";
static const String newValue = "{\"new\":2}";

static void reset()
{
    LITTLEFS = {};
    LITTLEFS.files = {{primary, oldValue}, {backup, oldValue}, {stage, oldValue}};
    assert(slot.pauseIfIdle());
    assert(slot.resume());
    #include "route.inc"
}

static void chunk(AsyncWebServerRequest &req, const String &name, size_t index,
                  const String &data, bool final)
{
    auto *bytes = reinterpret_cast<uint8_t *>(const_cast<char *>(data.data()));
    async_server.upload(&req, name, index, bytes, data.size(), final);
}

static void reply(AsyncWebServerRequest &req, int code)
{
    async_server.complete(&req);
    assert(req.responses == std::vector<int>{code});
}

static void oldFilesIntact()
{
    assert(LITTLEFS.files == (std::map<String, String>{{primary, oldValue},
            {backup, oldValue}, {stage, oldValue}}));
}

static void successfulImport()
{
    reset();
    AsyncWebServerRequest req;
    chunk(req, "default.cfg", 0, newValue.substr(0, 4), false);
    assert(LITTLEFS.files.at(primary) == oldValue);
    // A full save can run while the upload owns its scratch file.
    auto ticket = slot.submit(42);
    fw::settings::SaveSlot<int>::Ticket claimed;
    assert(ticket && slot.claim(claimed) && claimed == ticket);
    assert(slot.complete(ticket, true));
    bool saved = false;
    assert(slot.collect(ticket, saved) && saved);
    chunk(req, "default.cfg", 4, newValue.substr(4), true);
    assert(LITTLEFS.files.at(primary) == oldValue);
    assert(req.responses.empty());
    LITTLEFS.onRename = [] { assert(!slot.pauseIfIdle()); };
    reply(req, 200);
    assert(LITTLEFS.files.at(primary) == newValue);
    assert(LITTLEFS.files.size() == 3);
    assert(LITTLEFS.files.at(backup) == oldValue);
    assert(LITTLEFS.files.at(stage) == oldValue);
    assert(slot.pauseIfIdle());
    assert(slot.resume());
}

static void disconnectedImport()
{
    reset();
    {
        AsyncWebServerRequest req;
        chunk(req, "default.cfg", 0, newValue.substr(0, 4), false);
        assert(LITTLEFS.files.at(primary) == oldValue);
    }
    oldFilesIntact();
    {
        AsyncWebServerRequest req;
        chunk(req, "default.cfg", 0, newValue, true);
        // Disconnect after the last file chunk but before request completion.
        assert(req.responses.empty());
    }
    oldFilesIntact();
    AsyncWebServerRequest retry;
    chunk(retry, "default.cfg", 0, newValue, true);
    reply(retry, 200);
}

static void overlappingUploads()
{
    reset();
    auto first = std::make_unique<AsyncWebServerRequest>();
    chunk(*first, "default.cfg", 0, newValue.substr(0, 4), false);
    {
        AsyncWebServerRequest second;
        chunk(second, "default.cfg", 0, "{\"other\":3}", true);
        reply(second, 503);
    }
    chunk(*first, "default.cfg", 4, newValue.substr(4), true);
    reply(*first, 200);
    AsyncWebServerRequest third;
    chunk(third, "last.cfg", 0, newValue.substr(0, 4), false);
    first.reset(); // A previous request must not clean up the new owner's file.
    chunk(third, "last.cfg", 4, newValue.substr(4), true);
    reply(third, 200);
    assert(LITTLEFS.files.at(primary) == newValue);
    assert(LITTLEFS.files.at(backup) == newValue);
    assert(LITTLEFS.files.at(stage) == oldValue);
    assert(LITTLEFS.files.size() == 3);
}

static void busyImport()
{
    for (int test = 0; test != 8; ++test)
    {
        const int state = test % 4;
        const bool saveFirst = test >= 4;
        reset();
        AsyncWebServerRequest req;
        if (!saveFirst)
            chunk(req, "default.cfg", 0, newValue.substr(0, 4), false);
        fw::settings::SaveSlot<int>::Ticket ticket = 0, claimed = 0;
        if (state == 3)
            assert(slot.pauseIfIdle()); // Reload or shutdown.
        else
        {
            ticket = slot.submit(42); // Pending save.
            assert(ticket);
            if (state >= 1)
                assert(slot.claim(claimed) != nullptr && claimed == ticket);
            if (state == 2)
                assert(slot.complete(ticket, true));
        }
        if (saveFirst)
            chunk(req, "default.cfg", 0, newValue.substr(0, 4), false);
        // The scratch upload can continue while the save or reload owns its slot.
        chunk(req, "default.cfg", 4, newValue.substr(4), true);
        assert(req.responses.empty());
        reply(req, 503);
        oldFilesIntact();
        if (state == 3)
            assert(slot.resume());
        else if (state == 0)
            assert(slot.cancel(ticket));
        else
        {
            if (state == 1)
                assert(slot.complete(ticket, true));
            bool saved = false;
            assert(slot.collect(ticket, saved) && saved);
        }
    }
}

static void failedImport()
{
    // The different failures must preserve both previous config files.
    for (int failure = 0; failure != 4; ++failure)
    {
        reset();
        if (failure == 0)
        {
            LITTLEFS.failOpen = "/cfg-upload.tmp";
        }
        else if (failure == 1)
            LITTLEFS.writeLimit = 5;
        else if (failure == 2)
            LITTLEFS.truncateOnClose = true;
        else
            LITTLEFS.failRename = true;
        AsyncWebServerRequest req;
        chunk(req, "default.cfg", 0, newValue.substr(0, 4), false);
        chunk(req, "default.cfg", 4, newValue.substr(4), true);
        reply(req, 500);
        oldFilesIntact();
        assert(slot.pauseIfIdle());
        assert(slot.resume());
        LITTLEFS.failOpen.clear();
        LITTLEFS.writeLimit = std::string::npos;
        LITTLEFS.truncateOnClose = LITTLEFS.failRename = false;
        AsyncWebServerRequest retry;
        chunk(retry, "default.cfg", 0, newValue, true);
        reply(retry, 200);
        assert(LITTLEFS.files.at(primary) == newValue);
    }
}

static void busyDeleteAndFormat()
{
    reset();
    assert(slot.pauseIfIdle());
    assert(removeStorageFile("default.cfg") == FileResult::Busy);
    assert(removeStorageFile("/last.cfg") == FileResult::Busy);
    assert(formatStorage() == FileResult::Busy);
    oldFilesIntact();
    assert(slot.resume());

    AsyncWebServerRequest upload;
    chunk(upload, "default.cfg", 0, newValue.substr(0, 4), false);
    assert(removeStorageFile("default.cfg") == FileResult::Busy && formatStorage() == FileResult::Busy);
    chunk(upload, "default.cfg", 4, newValue.substr(4), true);
    reply(upload, 200);

    LITTLEFS.onRemove = [] { assert(!slot.pauseIfIdle()); };
    config.keep_absent_keys = true;
    assert(removeStorageFile("/last.cfg") == FileResult::Ok && !LITTLEFS.exists(backup));
    assert(config.keep_absent_keys); // The main file still holds them.
    LITTLEFS.onFormat = [] { assert(!slot.pauseIfIdle()); };
    assert(formatStorage() == FileResult::Ok && LITTLEFS.files.empty());
    assert(!config.keep_absent_keys);
    assert(slot.pauseIfIdle());
    assert(slot.resume());

    reset();
    LITTLEFS.failFormat = true;
    config.keep_absent_keys = true;
    assert(formatStorage() == FileResult::Failed && config.keep_absent_keys);
    oldFilesIntact();

    reset();
    assert(removeStorageFile("default.cfg") == FileResult::Ok && config.keep_absent_keys);
    assert(removeStorageFile("last.cfg") == FileResult::Ok && !config.keep_absent_keys);
    assert(slot.pauseIfIdle());
    assert(slot.resume());
}

// A format frees the file descriptors, so whoever uses the volume keeps it out.
static void formatAndUsers()
{
    using fw::storage::FlashUse;
    reset();
    {
        const FlashUse reader, second;
        assert(reader && second && fw::web::beginFormat() == FileResult::Busy);
        assert(slot.pauseIfIdle() && slot.resume()); // The refusal gave the pause back.
    }
    assert(fw::web::beginFormat() == FileResult::Ok);
    {
        const FlashUse late;
        assert(!late && removeStorageFile("note.txt") == FileResult::Busy);
    }
    fw::web::endFormat();
    assert(FlashUse() && !fw::storage::flashFormats());
    // A removal is a use too.
    LITTLEFS.files["note.txt"] = LITTLEFS.files["/note.txt"] = "x";
    LITTLEFS.onRemove = [] { assert(!fw::storage::FlashClaim::take()); };
    assert(removeStorageFile("note.txt") == FileResult::Ok);
    LITTLEFS.onRemove = nullptr;
    assert(fw::storage::FlashClaim::take());
}

// A format and an open file keep each other out.
static void formatAndUploads()
{
    reset();
    auto slow = std::make_unique<AsyncWebServerRequest>();
    chunk(*slow, "note.txt", 0, "ab", false);
    assert(fw::web::beginFormat() == FileResult::Busy);
    slow.reset(); // The browser is gone.
    assert(fw::web::beginFormat() == FileResult::Ok && fw::web::beginFormat() == FileResult::Busy);
    for (const char *name : {"note.txt", "default.cfg"})
    {
        AsyncWebServerRequest late;
        chunk(late, name, 0, newValue, true);
        reply(late, 503);
        assert(removeStorageFile(name) == FileResult::Busy);
    }
    assert(!slot.pauseIfIdle());
    fw::web::endFormat();
    assert(slot.pauseIfIdle() && slot.resume());
    // Every way out of an upload gives its place back.
    for (int way = 0; way < 4; ++way)
    {
        AsyncWebServerRequest upload;
        if (way == 1)
            LITTLEFS.writeLimit = 1;
        chunk(upload, way == 2 ? "default.cfg" : "note.txt", 0, newValue, way != 3);
        if (way == 3)
            chunk(upload, "note.txt", 99, "out of order", true);
        async_server.complete(&upload);
        LITTLEFS.writeLimit = std::string::npos;
        assert(formatStorage() == FileResult::Ok);
    }
}

// The old settings must stay in flash during a trial of new ones.
static void trialRunning()
{
    reset();
    fw::settings::locked = true;
    AsyncWebServerRequest upload;
    for (const char *name : {"default.cfg", "last.cfg"})
        assert(removeStorageFile(name) == FileResult::OnTrial);
    assert(formatStorage() == FileResult::OnTrial);
    chunk(upload, "default.cfg", 0, newValue, true);
    reply(upload, 409);
    assert(upload.responseText.find("trial") != std::string::npos);
    oldFilesIntact();
    assert(slot.pauseIfIdle() && slot.resume());

    // An unsigned trial does not keep the owner from it.
    reset();
    fw::settings::locked = false;
    AsyncWebServerRequest own;
    fw::settings::plainTrial = true;
    chunk(own, "default.cfg", 0, newValue, true);
    reply(own, 200);
    assert(LITTLEFS.files.at(primary) == newValue && !fw::settings::plainTrial);
    fw::settings::plainTrial = true;
    assert(removeStorageFile("last.cfg") == FileResult::Ok);
    fw::settings::plainTrial = true;
    assert(formatStorage() == FileResult::Ok && !ownerActs);
    fw::settings::locked = true;

    // Other files are free, and so is everything after the trial.
    AsyncWebServerRequest other, later;
    chunk(other, "note.txt", 0, newValue, true);
    reply(other, 200);
    assert(removeStorageFile("note.txt") == FileResult::Ok && !LITTLEFS.exists("/note.txt"));
    fw::settings::locked = false;
    chunk(later, "default.cfg", 0, newValue, true);
    reply(later, 200);
}

// A backup never switches the signed commands on, and the user hears about it.
static void switchInBackup()
{
    for (const char *name : {"default.cfg", "last.cfg"})
    {
        reset();
        AsyncWebServerRequest on, off, unchecked;
        chunk(on, name, 0, "{\"on\":true}", true);
        LITTLEFS.onRename = [] { assert(LITTLEFS.files.at("/cfg-upload.tmp") == "{\"on\":false}"); };
        reply(on, 200);
        LITTLEFS.onRename = nullptr;
        assert(LITTLEFS.files.at("/" + String(name)) == "{\"on\":false}");
        assert(on.responseText.find("switch them on again") != String::npos);
        chunk(off, name, 0, newValue, true);
        reply(off, 200);
        assert(off.responseText.find("witch") == String::npos);
        checkWorks = false;
        chunk(unchecked, name, 0, "{\"on\":true}", true);
        reply(unchecked, 500);
        checkWorks = true;
        assert(LITTLEFS.files.at("/" + String(name)) == newValue && LITTLEFS.files.size() == 3);
        // The mode in use goes off as well, so that no later save brings it back, but only with the file.
        for (const fw::CommandMode mode : {fw::CommandMode::Signed, fw::CommandMode::Insecure})
        {
            config.message_commands = mode;
            checkWorks = false;
            AsyncWebServerRequest failed, good;
            chunk(failed, name, 0, newValue, true);
            reply(failed, 500);
            checkWorks = true;
            fw::settings::locked = true;
            AsyncWebServerRequest onTrial;
            chunk(onTrial, name, 0, newValue, true);
            reply(onTrial, 409);
            fw::settings::locked = false;
            assert(config.message_commands == mode);
            chunk(good, name, 0, newValue, true);
            reply(good, 200);
            assert(config.message_commands == fw::CommandMode::Off);
            assert(good.responseText.find("switch them on again") != String::npos);
        }
    }
    AsyncWebServerRequest other;
    // The backup too, which a start uses when the new file cannot be read.
    reset();
    LITTLEFS.files[backup] = "{\"on\":true}";
    AsyncWebServerRequest text, last;
    chunk(text, "default.cfg", 0, newValue, true);
    LITTLEFS.onRename = [] { assert(LITTLEFS.files.at(backup) == "{\"on\":false}"); };
    reply(text, 200);
    LITTLEFS.onRename = nullptr;
    assert(text.responseText.find("witch") == std::string::npos && LITTLEFS.files.at(primary) == newValue);
    LITTLEFS.files.erase(backup);
    chunk(last, "default.cfg", 0, newValue, true);
    reply(last, 200);
    assert(LITTLEFS.files.at(primary) == newValue && !LITTLEFS.exists(backup));
    // If that fails, nothing changes.
    reset();
    backupWorks = false;
    AsyncWebServerRequest refused;
    chunk(refused, "default.cfg", 0, newValue, true);
    reply(refused, 500);
    oldFilesIntact();
    backupWorks = true;
    chunk(other, "note.txt", 0, "true", true);
    reply(other, 200);
    assert(LITTLEFS.files.at("/note.txt") == "true");
    config.message_commands = fw::CommandMode::Signed;
    AsyncWebServerRequest note;
    chunk(note, "note.txt", 0, "true", true);
    reply(note, 200);
    assert(config.message_commands == fw::CommandMode::Signed);
    config.message_commands = fw::CommandMode::Off;
}

// A wrong file does not get in the way of a good one, and the user hears why.
static void otherFileAsSettings()
{
    for (const char *name : {"default.cfg", "last.cfg"})
    {
        reset();
        AsyncWebServerRequest wrong, good;
        chunk(wrong, name, 0, "no settings", true);
        reply(wrong, 400);
        assert(wrong.responseText.find("not a settings file") != String::npos);
        oldFilesIntact();
        // A backup that is no settings file cannot switch anything on.
        LITTLEFS.files[backup] = "no settings";
        chunk(good, name, 0, newValue, true);
        reply(good, 200);
        assert(LITTLEFS.files.at("/" + String(name)) == newValue);
    }
}

static void ordinaryUpload()
{
    reset();
    AsyncWebServerRequest req;
    chunk(req, "example.txt", 0, "abc", false);
    chunk(req, "example.txt", 3, "def", true);
    assert(req.responses.empty());
    reply(req, 200);
    assert(LITTLEFS.files.at("/example.txt") == "abcdef");
    LITTLEFS.files.erase("/example.txt");
    oldFilesIntact();
}

static void ordinaryFailure()
{
    for (int failure = 0; failure != 3; ++failure)
    {
        reset();
        if (failure == 0)
            LITTLEFS.failOpen = "/example.txt";
        else if (failure == 1)
            LITTLEFS.writeLimit = 2;
        else
            LITTLEFS.capacity = LITTLEFS.usedBytes() + 1;
        AsyncWebServerRequest req;
        chunk(req, "example.txt", 0, "abc", false);
        chunk(req, "example.txt", 3, "def", true);
        assert(req.responses.empty());
        reply(req, 500);
        oldFilesIntact();
    }
}

static void invalidFileNames()
{
    // The file system would find default.cfg by some of them, past its protection.
    for (const char *text : {(const char *)nullptr, "", "./default.cfg", "/./default.cfg", "x/../default.cfg", "//default.cfg", ".//default.cfg", "..", ".", "/", "a/", "a/..", "../a"})
    {
        const String name(text);
        reset();
        LITTLEFS.onOpen = [] { assert(false && "Invalid name reached file open"); };
        LITTLEFS.onRemove = [] { assert(false && "Invalid name reached file remove"); };
        AsyncWebServerRequest upload;
        chunk(upload, name, 0, newValue, true);
        reply(upload, 500);
        assert(removeStorageFile(name) == FileResult::Failed);
        oldFilesIntact();
    }
}

static void reservedStagingFiles()
{
    reset();
    for (const String &filename : {stage, String("cfg-upload.tmp")})
    {
        AsyncWebServerRequest request;
        chunk(request, filename, 0, newValue, true);
        reply(request, 409);
        oldFilesIntact();
    }
    AsyncWebServerRequest first;
    chunk(first, "default.cfg", 0, newValue, true);
    assert(removeStorageFile("cfg-upload.tmp") == FileResult::Busy);
    reply(first, 200);
    assert(LITTLEFS.files.at(primary) == newValue);
}

static void refusedUpload()
{
    for (const String &name : {String("default.cfg"), String("last.cfg"), String("example.txt")})
    {
        reset();
        LITTLEFS.onOpen = [] { assert(false && "A refused upload opened a file"); };
        LITTLEFS.onRemove = [] { assert(false && "A refused upload removed a file"); };
        AsyncWebServerRequest stranger;
        stranger.loggedIn = false;
        chunk(stranger, name, 0, newValue.substr(0, 4), false);
        assert(!stranger._tempObject && !stranger.disconnectCallback);
        chunk(stranger, name, 4, newValue.substr(4), true);
        // One request may carry a second file.
        chunk(stranger, name, 0, newValue, true);
        oldFilesIntact();

        // The refused request is still open and must not hold the staged file.
        LITTLEFS.onOpen = LITTLEFS.onRemove = nullptr;
        AsyncWebServerRequest owner;
        chunk(owner, name, 0, newValue.substr(0, 4), false);
        chunk(stranger, name, 0, "{\"other\":3}", true);
        chunk(owner, name, 4, newValue.substr(4), true);
        reply(stranger, 401);
        reply(owner, 200);
        assert(LITTLEFS.files.at("/" + name) == newValue);
    }

    reset();
    AsyncWebServerRequest empty;
    empty.loggedIn = false;
    reply(empty, 401);
    AsyncWebServerRequest noFile;
    reply(noFile, 500);
    oldFilesIntact();
}

int main(int argc, char **argv)
{
    const std::pair<const char *, void (*)()> tests[] = {
        {"success", successfulImport}, {"disconnect", disconnectedImport},
        {"overlap", overlappingUploads}, {"busy", busyImport},
        {"failure", failedImport}, {"delete_format", busyDeleteAndFormat},
        {"ordinary", ordinaryUpload}, {"ordinary_failure", ordinaryFailure},
        {"reserved", reservedStagingFiles}, {"invalid_names", invalidFileNames},
        {"refused", refusedUpload}, {"trial", trialRunning}, {"switch", switchInBackup},
        {"other_file", otherFileAsSettings}, {"users", formatAndUsers}, {"format", formatAndUploads},
    };
    for (const auto &test : tests)
    {
        if (argc > 1 && String(argv[1]) != test.first)
            continue;
        test.second();
        std::printf("PASS %s\n", test.first);
    }
}
