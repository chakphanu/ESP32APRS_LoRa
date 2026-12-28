#include "api_files.h"
#include "app/power_activity.h"
#include "config.h"
#include "config_files.h"
#include "job.h"
#include "request_guard.h"
#include "storage/flash_gate.h"
#include "storage/log_store.h"
#include <ESPAsyncWebServer.h>
#include <LITTLEFS.h>
#ifdef SDCARD
#include <SD.h>
#include "storage/sd.h"
Card SD;
bool sdCardMounted = false;
#endif
#include <cstdio>
#include <iostream>

Configuration config;
Flash LITTLEFS;
static AsyncWebServer &server = *new AsyncWebServer(80);
static const std::string login = "Authorization: Basic good\r\n";
static std::string calls;
static fw::web::FileResult result = fw::web::FileResult::Ok;

namespace fw::web {
FileResult removeStorageFile(const String &name)
{
    calls += "remove " + std::string(name.c_str()) + "\n";
    return result;
}
static storage::FlashClaim claim;
FileResult beginFormat()
{
    calls += "format\n";
    if (result == FileResult::Ok)
        claim = storage::FlashClaim::take();
    return result == FileResult::Ok && !claim ? FileResult::Busy : result;
}
void endFormat() { claim.release(); }
Problem problemOf(FileResult) { return {"why", "the reason"}; }
int statusOf(FileResult result) { return result == FileResult::Ok ? 200 : result == FileResult::OnTrial ? 409 : 503; }
} // namespace fw::web

void fw::power::noteStandbyActivity() {}
bool checkBasicAuthentication(const char *hash, const char *, const char *) { return !std::strcmp(hash, "good"); }
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return ""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

// Called after each part that the device has sent.
static void (*between)() = nullptr;
static AsyncClient *current;

static std::string talk(const std::string &start, const std::string &body = "", const std::string &headers = login)
{
    auto *client = current = new AsyncClient;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::string text = start + " HTTP/1.1\r\nHost: a\r\nContent-Type: application/json\r\n" + headers +
                       (body.empty() ? "" : "Content-Length: " + std::to_string(body.size()) + "\r\n") + "\r\n" + body;
    client->receive(&text[0], text.size());
    for (int i = 0; i < 1000 && AsyncClient::alive; ++i)
    {
        if (between)
            between();
        if (!AsyncClient::alive) // The browser went away in between.
            break;
        client->acknowledge();
    }
    if (AsyncClient::alive)
        client->close();
    return AsyncClient::output;
}

// The status and the body, with the chunks put together.
static std::string answer(const std::string &start, const std::string &body = "", const std::string &headers = login)
{
    const std::string all = talk(start, body, headers);
    const size_t end = all.find("\r\n\r\n");
    std::string text = all.substr(end + 4);
    if (all.find("chunked") < end)
    {
        std::string whole;
        for (size_t at = 0;;)
        {
            const size_t size = std::stoul(text.substr(at), nullptr, 16), start = text.find("\r\n", at) + 2;
            if (!size)
                break;
            whole += text.substr(start, size);
            at = start + size + 2;
        }
        text = whole;
    }
    if (!text.empty() && text[0] == '{')
        printf("%s\n", text.c_str());
    return all.substr(9, 3) + " " + text;
}
static std::string post(const std::string &body) { return answer("POST /api/v1/files", body); }
static bool has(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

static void testLogin()
{
    LITTLEFS.files = {{"/default.cfg", {"secret"}}};
    for (const char *start : {"GET /api/v1/files", "GET /api/v1/files?card=1", "GET /download?FILE=default.cfg"})
    {
        const std::string refused = talk(start, "", "");
        assert(refused.substr(9, 3) == "401" && !has(refused, "secret") && !has(refused, "default"));
    }
    assert(talk("POST /api/v1/files", "{\"delete\":\"a\"}", "").substr(9, 3) == "401");
    assert(talk("POST /api/v1/files", "{\"format\":true}", login + "Origin: http://b\r\n").substr(9, 3) == "403");
    assert(calls.empty());
}

static void testList()
{
    config.timeZone = 7;
    const std::string path = "GET /api/v1/files";
    LITTLEFS.files.clear();
    std::string all = answer(path);
    assert(has(all, "200 {\"total\":3538944,\"used\":1234567,\"time_zone\":7,"));
    assert(all.substr(all.size() - 12) == ",\"files\":[]}");
#ifdef SDCARD
    assert(has(all, "\"card\":true,"));
#else
    assert(!has(all, "\"card\""));
#endif
    LITTLEFS.files = {{"/a.csv", {"12345", 1798000000}}, {"logs", {"", 5, true}}};
    all = answer(path);
    assert(has(all, "\"files\":[{\"name\":\"a.csv\",\"time\":1798000000,\"size\":5},{\"name\":\"logs\",\"time\":5,\"directory\":true}]}"));
    // No file is left out, whatever its name is.
    LITTLEFS.files.clear();
    for (int i = 0; i < 60; ++i)
        LITTLEFS.files[std::string(253, '\1') + std::to_string(10 + i)] = {"x", 1};
    all = answer(path);
    size_t count = 0;
    for (size_t at = 0; (at = all.find("\"size\":1", at)) != std::string::npos; ++at)
        ++count;
    assert(count == 60);
}

static void testDownload()
{
    LITTLEFS.files = {{"/a b.x", {std::string(5000, 'x') + "end"}}, {"/page.htm", {"<script>"}}};
    for (const char *name : {"a%20b.x", "/a%20b.x"})
    {
        const std::string file = talk(std::string("GET /download?FILE=") + name);
        assert(file.substr(9, 3) == "200" && has(file, "Content-Length: 5003\r\n") && has(file, "xend"));
        assert(has(file, "attachment; filename=\"a b.x\""));
    }
    assert(has(talk("GET /download?FILE=page.htm"), "Content-Type: application/octet-stream\r\n"));
    LITTLEFS.files["/./a b.x"] = LITTLEFS.files["//a b.x"] = {"found"};
    for (const char *name : {"", "?FILE=", "?FILE=none", "?FILE=./a%20b.x", "?FILE=//a%20b.x"})
        assert(talk(std::string("GET /download") + name).substr(9, 3) == "404");
}

static void testChange()
{
    using fw::web::FileResult;
    for (const char *form : {"{", "{}", "[]", "{\"delete\":1}", "{\"format\":false}", "{\"format\":\"x\"}"})
        assert(post(form).substr(0, 3) == "400");
    assert(calls.empty());
    assert(post("{\"delete\":\"a \\\"b\\\".csv\"}") == "200 {}" && calls == "remove a \"b\".csv\n");
    calls.clear();
    result = FileResult::OnTrial;
    assert(post("{\"delete\":\"default.cfg\"}") == "409 {\"error\":\"the reason\",\"code\":\"why\"}");
    result = FileResult::Busy;
    assert(post("{\"format\":true}") == "503 {\"error\":\"the reason\",\"code\":\"why\"}" && calls == "remove default.cfg\nformat\n");
    result = FileResult::Ok;
    calls.clear();
    // It takes long, so it runs in a task of its own. Meanwhile nobody opens a file.
    taskFits = false;
    assert(post("{\"format\":true}").substr(0, 3) == "503" && !fw::storage::flashFormats());
    taskFits = true;
    LITTLEFS.files = {{"/a", {"x"}}};
    for (const bool good : {false, true})
    {
        LITTLEFS.formats = good;
        assert(has(post("{\"format\":true}"), "200 {\"job\":") && LITTLEFS.files.size() == 1);
        for (const char *start : {"GET /api/v1/files", "GET /download?FILE=a"})
            assert(answer(start).substr(0, 3) == "503");
        task(taskParameter);
        assert(LITTLEFS.files.empty() == good && !fw::storage::flashFormats() && answer("GET /api/v1/files").substr(0, 3) == "200");
        assert(has(answer("GET /api/v1/device/job"), good ? "\"running\":false}" : "\"running\":false,\"failed\":\"the reason\",\"code\":\"why\"}"));
    }
    calls.clear();
    // The longest name, in the longest form.
    std::string escaped;
    for (int i = 0; i < 255; ++i)
        escaped += "\\u0041";
    assert(post("{\"delete\":\"" + escaped + "\"}") == "200 {}" && calls == "remove " + std::string(255, 'A') + "\n");
    calls.clear();
#ifdef LOG_FILE
    using namespace fw::storage;
    const char row[] = "2026-12-22 10:00:00,1\r\n";
    assert(logStore().push(LogKind::Tracker, "h\r\n", 3, row, sizeof(row) - 1, 0) == LogStore::Result::Stored);
    assert(has(answer("GET /api/v1/files"), "{\"name\":\"trk\",\"rows\":1,\"oldest\":\"2026-12-22 10:00:00\""));
    assert(post("{\"clear_log\":true}") == "200 {}" && !logStore().stats().rows[0]);
#else
    assert(post("{\"clear_log\":true}").substr(0, 3) == "400" && !has(answer("GET /api/v1/files"), "\"log"));
#endif
}

// Whether a format could start now.
static bool volumeFree() { return bool(fw::storage::FlashClaim::take()); }
static int parts, closes;

// A format frees the file descriptors, so an open file or directory keeps it out.
static void testFormatGate()
{
    LITTLEFS.files = {{"/big", {std::string(40000, 'x')}}};
    for (int i = 0; i < 600; ++i)
        LITTLEFS.files["/f" + std::to_string(1000 + i)] = {std::string(10, 'y'), 1};
    between = [] {
        if (++parts <= 3) // Still on its way.
            assert(!AsyncClient::alive || !volumeFree());
    };
    File::closing = [] { assert(!volumeFree()); ++closes; };
    for (const char *start : {"GET /download?FILE=big", "GET /api/v1/files"})
    {
        parts = 0;
        assert(talk(start).substr(9, 3) == "200" && parts > 3 && volumeFree());
    }
    assert(closes > 0); // The download closed its File while it still held the volume.
    // The browser goes away in the middle of the answer.
    for (const char *start : {"GET /download?FILE=big", "GET /api/v1/files"})
    {
        between = [] {
            if (++parts < 3)
                return;
            assert(!volumeFree());
            current->close();
        };
        parts = 0;
        talk(start);
        assert(parts == 3 && !AsyncClient::alive && volumeFree());
    }
    between = nullptr;
    File::closing = nullptr;
    for (const char *name : {"", "?FILE=none"})
        assert(talk(std::string("GET /download") + name).substr(9, 3) == "404" && volumeFree());
    // While a format has the volume, the card can still be read.
    const auto format = fw::storage::FlashClaim::take();
    assert(answer("GET /api/v1/files").substr(0, 3) == "503" && talk("GET /download?FILE=big").substr(9, 3) == "503");
#ifdef SDCARD
    sdCardMounted = true;
    SD.files = {{"/x.csv", {"1", 9}}};
    assert(answer("GET /api/v1/files?card=1").substr(0, 3) == "200");
    assert(talk("GET /download?FILE=x.csv&card=1").substr(9, 3) == "200");
    sdCardMounted = false;
#endif
}

static void testCard()
{
#ifdef SDCARD
    SD.files = {{"/x.csv", {"1", 9}}, {"/y.csv", {"22", 9}}};
    LITTLEFS.files = {{"/x.csv", {"flash"}}};
    assert(answer("GET /api/v1/files?card=1") == "200 {\"missing\":true,\"files\":[]}");
    assert(talk("GET /download?FILE=x.csv&card=1").substr(9, 3) == "404");
    assert(post("{\"delete\":\"x.csv\",\"card\":true}").substr(0, 3) == "503" && SD.files.size() == 2);
    sdCardMounted = true;
    assert(answer("GET /api/v1/files?card=1") ==
           "200 {\"type\":\"SDHC/SDXC\",\"total\":32000000000,\"files\":[{\"name\":\"x.csv\",\"time\":9,\"size\":1},{\"name\":\"y.csv\",\"time\":9,\"size\":2}]}");
    const std::string file = talk("GET /download?FILE=x.csv&card=1");
    assert(file.substr(file.size() - 5) == "\r\n\r\n1");
    SD.files["/./x.csv"] = {"1", 9};
    for (const char *name : {"", "./x.csv", "a/../x.csv"})
        assert(post(std::string("{\"delete\":\"") + name + "\",\"card\":true}").substr(0, 3) == "503" && SD.files.size() == 3);
    SD.files.erase("/./x.csv");
    assert(post("{\"delete\":\"x.csv\",\"card\":true}") == "200 {}" && SD.files.size() == 1 && LITTLEFS.files.size() == 1);
    // Pulled out while the list is on its way: the answer still ends well.
    for (int i = 0; i < 60; ++i)
        SD.files[std::string(253, 'a') + std::to_string(10 + i)] = {"x", 1};
    between = [] { sdCardMounted = false; };
    const std::string cut = answer("GET /api/v1/files?card=1");
    between = nullptr;
    assert(cut.size() < 60 * 253 && cut.substr(cut.size() - 2) == "]}");
#else
    assert(answer("GET /api/v1/files?card=1").substr(0, 3) == "404");
    assert(talk("GET /download?FILE=x&card=1").substr(9, 3) == "404");
    assert(post("{\"delete\":\"x\",\"card\":true}").substr(0, 3) == "503");
#endif
    assert(calls.empty());
}

int main()
{
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    fw::web::guardRequests(server);
    fw::web::registerFilesApi(server);
    fw::web::registerJobs(server);
    server.begin();
    testLogin();
    testList();
    testDownload();
    testFormatGate();
    testChange();
    testCard();
}
