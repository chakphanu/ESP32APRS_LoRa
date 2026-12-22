#pragma once
#include <Arduino.h>

constexpr int HTTP_GET = 1, HTTP_POST = 2, HTTP_DELETE = 4, HTTP_ANY = 127;

struct AsyncWebHeader
{
    String text;
    const String &value() const { return text; }
};
struct AsyncWebServerResponse
{
    int status;
    String text;
    std::map<String, String> headers;
    void addHeader(const char *name, const char *value) { headers[name] = value; }
};
struct Address { String toString() const { return "192.0.2.1"; } };
struct AsyncClient { Address remoteIP() const { return {}; } };

struct AsyncWebServerRequest
{
    int verb = HTTP_GET;
    String path = "/", to = "192.168.1.5", login;
    size_t arguments = 0, body = 0;
    std::map<String, AsyncWebHeader> headers;
    std::vector<std::unique_ptr<AsyncWebServerResponse>> sent;
    std::function<void()> gone;
    AsyncClient peer;

    int method() const { return verb; }
    const String &url() const { return path; }
    const String &host() const { return to; }
    size_t args() const { return arguments; }
    size_t contentLength() const { return body; }
    AsyncClient *client() { return &peer; }
    void addInterestingHeader(const char *) {}
    const AsyncWebHeader *getHeader(const String &name) const
    {
        const auto found = headers.find(name);
        return found == headers.end() ? nullptr : &found->second;
    }
    bool authenticate(const char *user, const char *password) const { return login == String(user) + ":" + password; }
    void requestAuthentication() { send(401, "", ""); }
    void onDisconnect(std::function<void()> callback) { gone = callback; }
    AsyncWebServerResponse *beginResponse(int status, const char *, const char *text)
    {
        return new AsyncWebServerResponse{status, text, {}};
    }
    AsyncWebServerResponse *beginResponse(const char *, size_t, std::function<size_t(uint8_t *, size_t, size_t)>)
    {
        return new AsyncWebServerResponse{200, "", {}};
    }
    void send(AsyncWebServerResponse *response) { sent.emplace_back(response); }
    void send(int status, const char *type, const char *text) { send(beginResponse(status, type, text)); }
};

struct AsyncWebHandler
{
    virtual ~AsyncWebHandler() = default;
    virtual bool canHandle(AsyncWebServerRequest *) { return false; }
    virtual void handleRequest(AsyncWebServerRequest *) {}
    virtual void handleUpload(AsyncWebServerRequest *, const String &, size_t, uint8_t *, size_t, bool) {}
};
struct AsyncWebServer
{
    std::vector<std::unique_ptr<AsyncWebHandler>> handlers;
    void addHandler(AsyncWebHandler *handler) { handlers.emplace_back(handler); }
};
