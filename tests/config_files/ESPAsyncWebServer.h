#pragma once
#include "LITTLEFS.h"
#include <cstdlib>
#include <functional>
#include <utility>
#include <vector>

struct AsyncWebServerResponse
{
    int status;
    String text;
    void addHeader(const char *, const char *) {}
};

struct AsyncWebServerRequest
{
    File _tempFile;
    void *_tempObject = nullptr;
    std::function<void()> disconnectCallback;
    std::vector<std::pair<String, String>> arguments;
    std::vector<int> responses;
    String responseText;

    ~AsyncWebServerRequest()
    {
        if (disconnectCallback)
            disconnectCallback();
        std::free(_tempObject);
        _tempFile.close();
    }
    void onDisconnect(std::function<void()> callback)
    {
        disconnectCallback = std::move(callback);
    }
    bool loggedIn = true;
    bool authenticate(const char *user, const char *password)
    {
        return loggedIn && String(user) == "user" && String(password) == "password";
    }
    void requestAuthentication() { send(401, "", ""); }
    bool hasArg(const String &name)
    {
        for (const auto &arg : arguments)
            if (arg.first == name)
                return true;
        return false;
    }
    size_t args() const { return arguments.size(); }
    String argName(size_t index) const { return arguments.at(index).first; }
    String arg(size_t index) const { return arguments.at(index).second; }
    void send(int status, const String &, const String &body)
    {
        responses.push_back(status);
        responseText = body;
    }
    AsyncWebServerResponse *beginResponse(int status, const char *, const char *text) { return new AsyncWebServerResponse{status, text}; }
    AsyncWebServerResponse *beginResponse(const char *, size_t, std::function<size_t(uint8_t *, size_t, size_t)>)
    {
        return new AsyncWebServerResponse{200, ""};
    }
    void send(AsyncWebServerResponse *response)
    {
        send(response->status, "", response->text);
        delete response;
    }
    void redirect(const String &) { responses.push_back(302); }
};

constexpr int HTTP_POST = 1;
struct MockServer
{
    using Request = std::function<void(AsyncWebServerRequest *)>;
    using Upload = std::function<void(AsyncWebServerRequest *, const String &,
                                      size_t, uint8_t *, size_t, bool)>;
    Request complete;
    Upload upload;

    void on(const char *, int, Request completion, Upload chunk)
    {
        complete = std::move(completion);
        upload = std::move(chunk);
    }
};
