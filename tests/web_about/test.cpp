#include "api_about.h"
#include "app/firmware_update.h"
#include "app/power_activity.h"
#include "app/restart.h"
#include "config.h"
#include "config_persistence.h"
#include "messaging/owner_acts.h"
#include "firmware_online.h"
#include "network/ppp.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>
#include <Update.h>
#include <WiFi.h>
#include <cstdio>
#include <iostream>

Configuration config;
WiFiMock WiFi;
pppType pppStatus;
std::string WiFiClient::answer, WiFiClient::request, WiFiClient::host;
int WiFiClient::port = 0;
bool WiFiClient::reachable = true;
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
static std::string progress() { return talk("GET /api/v1/device/update"); }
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
    std::strcpy(pppStatus.imei, "secret");
    for (const char *path : {"about", "release", "update"})
    {
        const std::string answer = talk(std::string("GET /api/v1/device/") + path, "", "");
        assert(answer.substr(0, 3) == "401" && !has(answer, "secret"));
    }
    assert(talk("POST /api/v1/device/update", "{\"url\":\"http://a/b\"}", "").substr(0, 3) == "401");
    assert(talk("POST /api/v1/device/update", "{\"url\":\"http://a/b\"}", login + "Origin: http://b\r\n").substr(0, 3) == "403");
    assert(!task && WiFiClient::request.empty());
}

static void testAbout()
{
    config.rf.type = 1;
    pppStatus = {};
    pppStatus.rssi = -127;
    WiFi.name.clear();
    std::string all = talk("GET /api/v1/device/about");
    assert(has(all, "\"board\":\"LilyGo T-Beam-1W\",\"file\":\"TBEAM_S3_1W\",\"version\":\"0.9\",\"build\":\"e\",\"rf\":\"SX1262\""));
    assert(has(all, "\"chip_id\":\"12345678ABCD\"") && has(all, "\"standard\":\"bgnlr\"") && has(all, "\"tx_power\":19.5,\"ssid\":\"\""));
    assert(has(all, "\"modem_rssi\":null"));
    // The longest texts, each byte escaped, and no terminator in the fields of the modem.
    std::memset(static_cast<void *>(&pppStatus), 1, sizeof(pppStatus));
    WiFi.name = std::string(32, '\1');
    config.rf.type = 200;
    all = talk("GET /api/v1/device/about");
    std::string longest;
    for (int i = 0; i < 20; ++i)
        longest += "\\u0001";
    assert(all.substr(0, 3) == "200" && has(all, "\"operator\":\"" + longest + "\"") && has(all, "\"rf\":\"NONE\""));
}

static void testRelease()
{
    const auto release = [](const std::string &json) {
        WiFiClient::answer = "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(json.size()) + "\r\n\r\n" + json;
        return talk("GET /api/v1/device/release");
    };
    assert(release("{\"version\":\"0.9\",\"build\":\"e\",\"date\":\"d\"}") == "200 {\"version\":\"0.9\",\"build\":\"e\",\"date\":\"d\",\"newer\":false}");
    assert(WiFiClient::host == "fw.nakhonthai.net" && WiFiClient::port == 80 && has(WiFiClient::request, "GET /LoRa/version.json HTTP/1.1\r\n"));
    // A text of the server stays a text.
    assert(release("{\"version\":\"1\\\",\\\"x\\\":\\\"\",\"build\":\"a\"}") == "200 {\"version\":\"1\\\",\\\"x\\\":\\\"\",\"build\":\"a\",\"date\":\"\",\"newer\":true}");
    assert(release("no").substr(0, 3) == "502" && release("{\"version\":\"" + std::string(500, 'x') + "\"}").substr(0, 3) == "502");
    WiFiClient::answer = "HTTP/1.1 404 Not Found\r\n\r\n";
    assert(talk("GET /api/v1/device/release").substr(0, 3) == "502");
    WiFiClient::reachable = false;
    assert(talk("GET /api/v1/device/release").substr(0, 3) == "502");
    WiFiClient::reachable = true;
}

static void testUpdate()
{
    for (const char *url : {"", "https://a/b", "ftp://a", "http://a/b c", "http://a/\\r\\nX: y", "http://a/\\u0e01"})
        assert(update(url).substr(0, 3) == "400");
    for (const char *form : {"{", "{}", "{\"url\":1}", "[]"})
        assert(talk("POST /api/v1/device/update", form).substr(0, 3) == "400");
    assert(update("http://a/" + std::string(400, 'x')).substr(0, 3) == "413");
    assert(!task && !fw::updateRuns());
    assert(progress() == "200 {\"running\":false}");

    onTrial = true;
    assert(update("http://a/b").substr(0, 3) == "409" && has(update("http://a/b"), "on trial") && !fw::updateRuns());
    onTrial = false;
    plainTrial = true; // An unsigned one ends for the update.
    taskFits = false;
    assert(update("http://a/b").substr(0, 3) == "503" && !fw::updateRuns());
    taskFits = true;
    assert(!plainTrial && !ownerActs);

    const auto fails = [](const char *reason) {
        assert(update("http://a:8080/b.bin") == "200 {}" && progress() == "200 {\"running\":true}");
        assert(has(update("http://a/b"), "Another update"));
        runTask();
        assert(progress() == std::string("200 {\"running\":false,\"failed\":\"") + reason + "\"}" && !restarts);
    };
    WiFiClient::reachable = false;
    fails("The server does not answer");
    WiFiClient::reachable = true;
    WiFiClient::answer = "HTTP/1.1 404 Not Found\r\n\r\n";
    fails("The server does not have this file");
    assert(WiFiClient::port == 8080 && has(WiFiClient::request, "GET /b.bin HTTP/1.1\r\nHost: a:8080\r\n"));
    WiFiClient::answer = "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nabcd";
    Update.room = false;
    fails("No room");
    Update.room = true;
    Update.good = false;
    fails("Bad file");
    Update.good = true;

    assert(update("http://a/b") == "200 {}");
    runTask();
    assert(restarts == 1 && Update.image == "abcd" && Update.size == 4);
    WiFiClient::answer = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2\r\nde\r\n0\r\n\r\n";
    assert(update("http://a/b") == "200 {}");
    runTask();
    assert(restarts == 2 && Update.image == "abcde" && Update.size == UPDATE_SIZE_UNKNOWN);
}

int main()
{
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    fw::web::guardRequests(server);
    fw::web::registerAboutApi(server);
    fw::web::registerOnlineUpdate(server);
    server.begin();
    testLogin();
    testAbout();
    testRelease();
    testUpdate();
}
