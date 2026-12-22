#include "firmware_upload.h"
#include "app/firmware_update.h"
#include "config_persistence.h"
#include "messaging/owner_acts.h"
#include "login.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>
#include <Update.h>
#include <config.h>
#include <app/restart.h>

using namespace fw::web;

// The check itself is in tests/web_login.
bool fw::web::loggedIn(AsyncWebServerRequest *request) { return request->authenticate(config.http_username, config.http_password); }
void fw::web::askLogin(AsyncWebServerRequest *request) { request->requestAuthentication(); }
void fw::web::newRequest(AsyncWebServerRequest *) {}

static AsyncWebServer server;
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

// The status of the refusal, or 0 when the request goes on to the routes.
static int refused(AsyncWebServerRequest &request)
{
    auto &guard = *server.handlers.at(0);
    if (!guard.canHandle(&request))
        return 0;
    guard.handleRequest(&request);
    assert(request.sent.size() == 1);
    return request.sent[0]->status;
}

static int post(std::map<String, AsyncWebHeader> headers, String host = "192.168.1.5", int method = HTTP_POST,
                const char *login = "admin:pw")
{
    AsyncWebServerRequest request;
    request.login = login;
    request.verb = method;
    request.path = "/system";
    request.to = host;
    request.arguments = 1;
    request.headers = std::move(headers);
    return refused(request);
}

static int get(String path, size_t arguments, std::map<String, AsyncWebHeader> headers = {}, size_t body = 0)
{
    AsyncWebServerRequest request;
    request.body = body;
    request.path = path;
    request.arguments = arguments;
    request.headers = std::move(headers);
    return refused(request);
}

static void testSource()
{
    // curl and scripts name no page.
    assert(post({}) == 0 && post({}, "") == 0);
    for (int method : {HTTP_POST, HTTP_DELETE, HTTP_ANY})
    {
        assert(post({{"Origin", {"http://192.168.1.5"}}}, "192.168.1.5", method) == 0);
        assert(post({{"Origin", {"http://evil.example"}}}, "192.168.1.5", method) == 403);
    }
    assert(post({{"Origin", {"http://Tracker.local:8080"}}}, "tracker.LOCAL:8080") == 0);
    assert(post({{"Origin", {"https://tracker.example"}}}, "tracker.example") == 0);
    for (const char *origin : {"null", "", "http://", "http://192.168.1.50", "http://192.168.1.5:81",
                               "http://192.168.1", "http://192.168.1.5.evil.example", "http://evil.example/192.168.1.5",
                               "http://192.168.1.5@evil.example", "192.168.1.5"})
        assert(post({{"Origin", {origin}}}) == 403);
    assert(post({{"Origin", {"http://192.168.1.5"}}}, "") == 403);

    assert(post({{"Sec-Fetch-Site", {"same-origin"}}}) == 0 && post({{"Sec-Fetch-Site", {"none"}}}) == 0);
    assert(post({{"Sec-Fetch-Site", {"cross-site"}}}) == 403 && post({{"Sec-Fetch-Site", {"same-site"}}}) == 403);
    assert(post({{"Referer", {"http://192.168.1.5/app?x#y"}}}) == 0);
    assert(post({{"Referer", {"http://evil.example/http://192.168.1.5/"}}}) == 403);
}

// Refused before the body arrives. Another site gets no login window.
static void testLogin()
{
    for (int method : {HTTP_POST, HTTP_DELETE, HTTP_ANY})
        for (const char *login : {"", "admin:no"})
        {
            assert(post({}, "192.168.1.5", method, login) == 401);
            assert(post({{"Origin", {"http://evil.example"}}}, "192.168.1.5", method, login) == 403);
        }
}

static void testGet()
{
    for (const char *path : {"/", "/app", "/system", "/api/v1/status"})
        assert(get(path, 0, {}, 1) == 405);
    for (const char *path : {"/", "/system", "/format", "/unknown"})
        assert(get(path, 0, {{"Origin", {"http://evil.example"}}}) == 0);
    for (const char *path : {"/", "/app", "/download", "/logram", "/api/v1/status"})
        assert(get(path, 1) == 0);
    for (const char *path : {"/system", "/format", "/delete", "/storage", "/radio", "/download/", "/apis", "/unknown"})
        assert(get(path, 1) == 405);
}

struct Upload : AsyncWebServerRequest
{
    explicit Upload(const char *user = "admin:pw") { login = user; }
    ~Upload() { if (gone) gone(); }
    void chunk(size_t index, String data, bool final = false)
    {
        handleFirmware(this, "firmware.bin", index, reinterpret_cast<uint8_t *>(&data[0]), data.size(), final);
    }
    const AsyncWebServerResponse &finish()
    {
        finishFirmware(this);
        assert(sent.size() == 1);
        return *sent[0];
    }
};

static bool failed(const AsyncWebServerResponse &response)
{
    return response.status == 500 && !response.text.empty();
}

static void testFirmware()
{
    {
        // Without login nothing is written, and only one answer is sent.
        Upload stranger("admin:no");
        stranger.chunk(0, "bad");
        stranger.chunk(3, "bad", true);
        assert(!Update.running && Update.image.empty() && stranger.finish().status == 401 && !restarts);
    }
    {
        // A second client can neither stop nor change a running update.
        Upload owner;
        owner.chunk(0, "ab");
        for (const char *user : {"", "admin:pw"})
        {
            Upload other(user);
            other.chunk(0, "xx");
            other.chunk(2, "yy", true);
            assert(other.finish().status == (user[0] ? 409 : 401));
        }
        assert(Update.running && !Update.aborted && !restarts);
        assert(fw::updateRuns());
        owner.chunk(2, "cd", true);
        // The answer goes first. Nothing else may start meanwhile.
        assert(Update.image == "abcd" && !restarts && owner.finish().status == 200 && !restarts);
        assert(!Update.aborted && fw::updateRuns());
    }
    assert(restarts == 1 && !Update.aborted && fw::updateRuns());
    fw::endUpdate(); // The restart did this.
    {
        Upload lost;
        lost.chunk(0, "ab");
    }
    assert(!Update.running && Update.aborted == 1);
    assert(!fw::updateRuns());
    {
        // The other update, from an address, is not ours to stop.
        assert(fw::beginUpdate() == fw::UpdateStart::Ok);
        Update.running = true;
        Upload late;
        late.chunk(0, "ab", true);
        const auto &answer = late.finish();
        assert(answer.status == 409 && answer.text.find("Another update") != String::npos);
        assert(Update.running && Update.aborted == 1 && fw::updateRuns());
        Update.running = false;
        fw::endUpdate();
    }
    {
        // The end of a trial restarts the device.
        onTrial = true;
        Upload early;
        early.chunk(0, "ab");
        early.chunk(2, "cd", true);
        const auto &answer = early.finish();
        assert(answer.status == 409 && answer.text.find("on trial") != String::npos);
        assert(!Update.running && !fw::updateRuns() && restarts == 1);
        onTrial = false;
    }
    {
        Update.room = false;
        Upload large;
        large.chunk(0, "ab", true);
        assert(failed(large.finish()) && large.sent[0]->text == R"({"error":"Bad file","code":"update_failed"})" && !fw::updateRuns());
        Update.room = true;
    }
    {
        Upload empty;
        assert(failed(empty.finish()));
    }
    Update.broken = true;
    {
        Upload bad;
        bad.chunk(0, "ab", true);
        assert(!Update.running && failed(bad.finish()) && bad.sent[0]->text == R"({"error":"Bad file","code":"update_failed"})" && Update.aborted == 1 && !fw::updateRuns());
    }
    Update.broken = false;
    {
        // The browser may go before it has the answer.
        Upload again;
        again.chunk(0, "ok", true);
    }
    assert(Update.image == "ok" && restarts == 2 && fw::updateRuns());
    fw::endUpdate();
    {
        // An unsigned trial ends for the update.
        plainTrial = true;
        Upload owner;
        owner.chunk(0, "ab");
        assert(Update.running && fw::updateRuns() && !plainTrial && !ownerActs);
    }
    assert(!Update.running && !fw::updateRuns());
}

// Empty credentials are a login like any other. They open nothing by themselves.
static void testEmptyCredentials()
{
    config = {"", ""};
    const unsigned before = restarts;
    for (const char *none : {"", "admin:admin", "x:"})
    {
        Upload stranger(none);
        stranger.chunk(0, "bad", true);
        assert(stranger.finish().status == 401);
    }
    assert(!Update.running && restarts == before);
    {
        Upload owner(":");
        owner.chunk(0, "new", true);
    }
    assert(Update.image == "new" && restarts == before + 1);
    config = ConfigMock{};
}

int main()
{
    guardRequests(server);
    assert(server.handlers.size() == 1);
    testSource();
    testLogin();
    testGet();
    testFirmware();
    testEmptyCredentials();
    std::puts("Web request guard and firmware upload passed");
}
