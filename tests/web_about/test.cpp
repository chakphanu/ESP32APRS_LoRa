#include "api_about.h"
#include "app/crash_report.h"
#include "app/firmware_update.h"
#include "app/power_activity.h"
#include "app/restart.h"
#include "config.h"
#include "config_files.h"
#include "config_persistence.h"
#include "messaging/owner_acts.h"
#include "firmware_online.h"
#include "http_get.h"
#include "job.h"
#include "network/modem.h"
#include "request_guard.h"
#include "storage/flash_gate.h"
#include <ESPAsyncWebServer.h>
#include <esp_efuse.h>
#include <LITTLEFS.h>
#include <Update.h>
#include <WiFi.h>
#include <cstdio>
#include <iostream>

Configuration config;
WiFiMock WiFi;
static fw::network::ModemInfo modem;
fw::network::ModemInfo fw::network::modemInfo() { return modem; }
std::string WiFiClient::answer, WiFiClient::request, WiFiClient::host;
int WiFiClient::port = 0;
bool WiFiClient::reachable = true, WiFiClient::open = false;
unsigned WiFiClient::pace = 0;
int32_t WiFiClient::patience = 0;
static AsyncWebServer &server = *new AsyncWebServer(80);
static const std::string login = "Authorization: Basic good\r\n";
static bool onTrial = false;

// An unsigned trial locks the saves until the owner acts.
static bool plainTrial = false, ownerActs = false;
fw::signed_at::OwnerActs::OwnerActs()
{
    assert(!ownerActs);
    ownerActs = true;
    plainTrial = false;
}
fw::signed_at::OwnerActs::~OwnerActs() { ownerActs = false; }
bool fw::settings::savesLocked() { return onTrial || plainTrial; }
uint8_t wifiModeEffective() { return 3; }
// A format holds the file system. Then nobody may ask it for its room.
unsigned Flash::totalBytes() { return assert(!fw::storage::flashFormats()), 4294967295U; }
unsigned Flash::usedBytes() { return assert(!fw::storage::flashFormats()), 4294967295U; }
void fw::power::noteStandbyActivity() {}
bool checkBasicAuthentication(const char *hash, const char *, const char *) { return !std::strcmp(hash, "good"); }
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return ""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

static std::string talk(const std::string &start, const std::string &body = "", const std::string &headers = login)
{
    auto *client = new AsyncClient;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::string text = start + " HTTP/1.1\r\nHost: a\r\nContent-Type: application/json\r\n" + headers +
                       (body.empty() ? "" : "Content-Length: " + std::to_string(body.size()) + "\r\n") + "\r\n" + body;
    client->receive(&text[0], text.size());
    for (int i = 0; i < 1000 && AsyncClient::alive; ++i)
        client->acknowledge();
    if (AsyncClient::alive)
        client->close();
    const std::string &all = AsyncClient::output;
    const std::string content = all.substr(all.find("\r\n\r\n") + 4);
    if (!content.empty() && content[0] == '{')
        printf("%s\n", content.c_str());
    return all.substr(9, 3) + " " + content;
}
static std::string update(const std::string &url) { return talk("POST /api/v1/device/update", "{\"url\":\"" + url + "\"}"); }
// The state of the job without its number, which only grows.
static unsigned lastJob = 0;
static std::string progress()
{
    const std::string all = talk("GET /api/v1/device/job");
    unsigned job;
    assert(all.substr(0, 11) == "200 {\"job\":" && sscanf(all.c_str() + 11, "%u", &job) == 1 && job == lastJob);
    return all.substr(all.find(',') + 1);
}
static bool started(const std::string &answer) { return answer == "200 {\"job\":" + std::to_string(++lastJob) + "}"; }
static std::string check() { return talk("POST /api/v1/device/release"); }
static bool has(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }
static void runTask()
{
    assert(task);
    task(taskParameter);
    task = nullptr;
}

static void testLogin()
{
    WiFi.name = "secret net";
    std::strcpy(modem.imei, "secret");
    for (const char *path : {"about", "job"})
    {
        const std::string answer = talk(std::string("GET /api/v1/device/") + path, "", "");
        assert(answer.substr(0, 3) == "401" && !has(answer, "secret"));
    }
    assert(talk("POST /api/v1/device/update", "{\"url\":\"http://a/b\"}", "").substr(0, 3) == "401");
    assert(talk("POST /api/v1/device/update", "{\"url\":\"http://a/b\"}", login + "Origin: http://b\r\n").substr(0, 3) == "403");
    assert(talk("POST /api/v1/device/release", "", "").substr(0, 3) == "401");
    assert(talk("POST /api/v1/device/release", "", login + "Origin: http://b\r\n").substr(0, 3) == "403");
    // A picture on another site cannot start it.
    assert(talk("GET /api/v1/device/release").substr(0, 3) != "200");
    assert(!task && WiFiClient::request.empty());
}

static void testAbout()
{
    config.rf.type = 1;
    modem = {};
    WiFi.name.clear();
    std::string all = talk("GET /api/v1/device/about");
    assert(has(all, "\"board\":\"LilyGo T-Beam-1W\",\"file\":\"TBEAM_S3_1W\",\"version\":\"0.9\",\"build\":\"e\",\"rf\":\"SX1262\""));
    assert(has(all, "\"start_cause\":\"user request (web)\",\"last_crash\":\"\""));
    assert(has(all, "\"chip_id\":\"00AB00000001\"") && has(all, "\"standard\":\"bgnlr\"") && has(all, "\"tx_power\":19.5,\"ssid\":\"\""));
    assert(has(all, "\"modem_rssi\":null") && has(all, "\"files_used\":4294967295,\"files\":4294967295"));
    {
        const auto format = fw::storage::FlashClaim::take();
        assert(has(talk("GET /api/v1/device/about"), "\"files_used\":null,\"files\":null"));
    }
    // The longest texts, each byte escaped, and no terminator in the fields of the modem.
    std::memset(static_cast<void *>(&modem), 1, sizeof(modem));
    WiFi.name = std::string(32, '\1');
    static const std::string crash(crashReportSize - 1, 'r');
    lastCrash = crash.c_str();
    config.rf.type = 200;
    all = talk("GET /api/v1/device/about");
    std::string longest;
    for (int i = 0; i < 20; ++i)
        longest += "\\u0001";
    assert(all.substr(0, 3) == "200" && has(all, "\"operator\":\"" + longest + "\"") && has(all, "\"rf\":\"NONE\""));
}

// The bits of the capacity are in two places of block 1, as esptool reads them.
static void testChipPsram()
{
    const auto about = [](unsigned code) {
        efuseBlock1[4] = (code & 3) << 3;
        efuseBlock1[5] = (code >> 2) << 19;
        return talk("GET /api/v1/device/about");
    };
    const long megabytes[] = {0, 8, 2, 16, 4};
    for (unsigned code = 0; code < 5; ++code)
        assert(has(about(code), "\"psram_chip\":" + std::to_string(megabytes[code] * 1048576) + ","));
    // A code that no chip has today, and eFuses that do not read: not known, never none.
    assert(has(about(5), "\"psram_chip\":null,"));
    efuseResult = -1;
    assert(has(about(1), "\"psram_chip\":null,"));
    efuseResult = ESP_OK;
}

static void testRelease()
{
    const std::string end = "\"running\":false,", failed = end + "\"failed\":\"The server of the firmware ";
    const auto release = [](const std::string &json) {
        WiFiClient::answer = "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(json.size()) + "\r\n\r\n" + json;
        assert(started(check()) && progress() == "\"running\":true}");
        runTask();
        return progress();
    };
    assert(release("{\"version\":\"0.9\",\"build\":\"e\",\"date\":\"d\"}") == end + "\"result\":{\"version\":\"0.9\",\"build\":\"e\",\"date\":\"d\",\"newer\":false}}");
    assert(WiFiClient::host == "fw.nakhonthai.net" && WiFiClient::port == 80 && has(WiFiClient::request, "GET /LoRa/version.json HTTP/1.1\r\nHost: fw.nakhonthai.net\r\n"));
    // A text of the server stays a text.
    assert(release("{\"version\":\"1\\\",\\\"x\\\":\\\"\",\"build\":\"a\"}") == end + "\"result\":{\"version\":\"1\\\",\\\"x\\\":\\\"\",\"build\":\"a\",\"date\":\"\",\"newer\":true}}");
    // Newer than 0.9e, not only another one: an older image would leave settings that it cannot read.
    const auto newer = [&](const std::string &version, const std::string &build) {
        const std::string answer = release("{\"version\":\"" + version + "\",\"build\":\"" + build + "\"}");
        assert(has(answer, "\"newer\":"));
        return has(answer, "\"newer\":true");
    };
    assert(newer("0.9", "f") && newer("0.10", "a") && newer("1.0", "a") && newer("1", "") && newer("0.9.1", "a"));
    assert(!newer("0.9", "e") && !newer("0.9", "a") && !newer("0.9", "") && !newer("0.8", "z") && !newer("0", "z") && !newer("0.9.0", "e"));
    for (const std::string &bad : {std::string("no"), std::string("{}"), "{\"version\":\"" + std::string(300, 'x') + "\"}", "{\"version\":\"" + std::string(5000, 'x') + "\"}"})
        assert(release(bad) == failed + "sent no version\",\"code\":\"no_version\"}");
    // The next one has nothing of the last one.
    const auto fails = [&](const std::string &reason) {
        const unsigned long before = testTime;
        assert(started(check()));
        // One at a time, and an update waits as well.
        assert(check().substr(0, 3) == "409" && update("http://a/b").substr(0, 3) == "409" && !fw::updateRuns());
        runTask();
        assert(progress() == failed + reason + "\",\"code\":\"" + (reason == "sent no version" ? "no_version" : "release_silent") + "\"}");
        return testTime - before;
    };
    WiFiClient::answer = "HTTP/1.1 404 Not Found\r\n\r\n";
    fails("does not answer");
    WiFiClient::reachable = false;
    assert(fails("does not answer") == 15000 && WiFiClient::patience == 15000);
    WiFiClient::reachable = true;
    // A server that is silent, and ones that send a character every four seconds, in the head and in the text.
    WiFiClient::open = true;
    WiFiClient::answer.clear();
    assert(fails("does not answer") <= 15002);
    WiFiClient::answer = "HTTP/1.1 200 OK\r\n\r\n{}";
    WiFiClient::pace = 4000;
    assert(fails("does not answer") <= 15002);
    WiFiClient::pace = 300;
    WiFiClient::answer = "HTTP/1.1 200 OK\r\nContent-Length: 90\r\n\r\n" + std::string(90, ' ');
    assert(fails("sent no version") <= 15002);
    WiFiClient::pace = 0;
    WiFiClient::open = false;
    // The question for the address may hang longer. The page hears of it in time.
    assert(started(check()));
    testTime += 15999;
    assert(progress() == "\"running\":true}");
    testTime += 1;
    assert(progress() == end + "\"failed\":\"It took too long\",\"code\":\"job_limit\"}" && check().substr(0, 3) == "409");
    runTask();
    taskFits = false;
    assert(check().substr(0, 3) == "503" && progress() == "\"running\":false}");
    taskFits = true;
}

// Whatever the pieces are, the content is whole or known not to be.
static void testContent()
{
    const auto get = [](const std::string &answer, bool &complete) {
        WiFiClient::answer = answer;
        fw::web::HttpGet http(1000, 1000);
        std::string all;
        uint8_t part[3];
        if (!http.begin("http://a:81/b"))
            return std::string("none");
        while (const size_t size = http.read(part, sizeof(part)))
            all.append(reinterpret_cast<char *>(part), size);
        complete = http.complete();
        return all;
    };
    bool complete;
    const std::string ok = "HTTP/1.1 200 OK\r\n", chunks = ok + "transfer-encoding: Chunked\r\n\r\n";
    assert(get(ok + "CONTENT-LENGTH: 7\r\nX: " + std::string(600, 'y') + "\r\n\r\nabcdefgh", complete) == "abcdefg" && complete);
    assert(get(ok + "Content-Length: 7\r\n\r\nabc", complete) == "abc" && !complete);
    assert(get(ok + "Content-Length: 0\r\n\r\nabc", complete).empty() && complete);
    assert(get(ok + "\r\nabcd", complete) == "abcd" && complete);
    assert(get(chunks + "5;x=1\r\nabcde\r\nA\r\n0123456789\r\n0\r\n\r\n", complete) == "abcde0123456789" && complete);
    for (const char *cut : {"", "5\r\nabc", "5\r\nabcde", "5\r\nabcde\r\n", "5\r\nabcde\r\n3", "-5\r\nabc", "x\r\n"})
        assert(get(chunks + cut, complete).size() <= 5 && !complete);
    for (const char *head : {"", "HTTP/1.1 200 OK", "HTTP/1.1 200 OK\r\nA: b\r\n", "FTP\r\n\r\n"})
        assert(get(head, complete) == "none");
    for (const std::string &url : {std::string("https://a/"), std::string("http:///a"), "http://" + std::string(128, 'a')})
        assert(!fw::web::HttpGet(1000, 1000).begin(url.c_str()));
}

static void testUpdate()
{
    for (const char *url : {"", "https://a/b", "ftp://a", "http://a/b c", "http://a/\\r\\nX: y", "http://a/\\u0e01"})
        assert(update(url).substr(0, 3) == "400");
    for (const char *form : {"{", "{}", "{\"url\":1}", "[]"})
        assert(talk("POST /api/v1/device/update", form).substr(0, 3) == "400");
    assert(update("http://a/" + std::string(400, 'x')).substr(0, 3) == "413");
    assert(!task && !fw::updateRuns());
    
    onTrial = true;
    assert(update("http://a/b").substr(0, 3) == "409" && has(update("http://a/b"), "on trial") && !fw::updateRuns());
    onTrial = false;
    plainTrial = true; // An unsigned one ends for the update.
    taskFits = false;
    assert(update("http://a/b").substr(0, 3) == "503" && !fw::updateRuns());
    taskFits = true;
    assert(!plainTrial && !ownerActs);

    const auto fails = [](const char *reason, const char *code) {
        assert(started(update("http://a:8080/b.bin")) && progress() == "\"running\":true}" && fw::updateRuns());
        assert(has(update("http://a/b"), "Another update") && check().substr(0, 3) == "409");
        runTask();
        assert(progress() == std::string("\"running\":false,\"failed\":\"") + reason + "\",\"code\":\"" + code + "\"}" && !restarts && !fw::updateRuns());
    };
    WiFiClient::reachable = false;
    fails("The server does not answer", "server_silent");
    WiFiClient::reachable = true;
    WiFiClient::answer = "HTTP/1.1 404 Not Found\r\n\r\n";
    fails("The server does not have this file", "no_file");
    assert(WiFiClient::port == 8080 && has(WiFiClient::request, "GET /b.bin HTTP/1.1\r\nHost: a:8080\r\n"));
    WiFiClient::answer = "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nabcd";
    Update.room = false;
    fails("No room", "update_failed");
    Update.room = true;
    Update.good = false;
    fails("Bad file", "update_failed");
    Update.good = true;
    // A part of an image is never installed.
    for (const char *cut : {"HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nabcd", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nabcd\r\n"})
    {
        WiFiClient::answer = cut;
        fails("The download broke off", "download_broken");
        assert(Update.image == "aborted");
    }
    WiFiClient::answer = "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nabcd";

    assert(started(update("http://a/b")));
    runTask();
    assert(restarts == 1 && Update.image == "abcd" && Update.size == 4);
    WiFiClient::answer = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2\r\nde\r\n0\r\n\r\n";
    assert(started(update("http://a/b")));
    runTask();
    assert(restarts == 2 && Update.image == "abcde" && Update.size == UPDATE_SIZE_UNKNOWN);
}

int main()
{
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    fw::web::guardRequests(server);
    fw::web::registerAboutApi(server);
    fw::web::registerJobs(server);
    fw::web::registerOnlineUpdate(server);
    server.begin();
    testLogin();
    testAbout();
    testChipPsram();
    testRelease();
    testContent();
    testUpdate();
}
