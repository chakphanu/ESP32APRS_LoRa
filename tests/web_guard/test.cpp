#include "firmware_upload.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>
#include <Update.h>
#include <config.h>
#include <app/restart.h>

using namespace fw::web;

static AsyncWebServer server;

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
    for (const char *path : {"/", "/app", "/aprsinfo", "/symbol", "/download", "/logram", "/api/v1/status"})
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
    return response.status == 200 && response.text.find("FAILED") != String::npos;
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
            assert(user[0] ? failed(other.finish()) : other.finish().status == 401);
        }
        assert(Update.running && !Update.aborted && !restarts);
        owner.chunk(2, "cd", true);
        assert(Update.image == "abcd" && restarts == 1 && waited == 1000);
        assert(owner.finish().text.find("DONE") != String::npos && !Update.aborted);
    }
    {
        Upload lost;
        lost.chunk(0, "ab");
    }
    assert(!Update.running && Update.aborted == 1);
    {
        // The other update, from an address, is not ours to stop.
        Update.running = true;
        Upload late;
        late.chunk(0, "ab", true);
        assert(failed(late.finish()) && Update.running && Update.aborted == 1);
        Update.running = false;
    }
    {
        Upload empty;
        assert(failed(empty.finish()));
    }
    Update.broken = true;
    {
        Upload bad;
        bad.chunk(0, "ab", true);
        assert(!Update.running && failed(bad.finish()) && Update.aborted == 1);
    }
    Update.broken = false;
    Upload again;
    again.chunk(0, "ok", true);
    assert(Update.image == "ok" && restarts == 2);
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
    Upload owner(":");
    owner.chunk(0, "new", true);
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
