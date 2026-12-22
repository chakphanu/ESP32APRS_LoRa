#pragma once
#include <Arduino.h>
#include <cassert>
#include <functional>
#include <map>
#include <memory>
#include <string>

constexpr int HTTP_GET = 1;

struct AsyncWebServerResponse
{
    int status;
    std::string type, text;
    size_t length;
    std::function<size_t(uint8_t *, size_t, size_t)> fill;
    std::map<std::string, std::string> headers;
    void addHeader(const char *name, const char *value) { headers[name] = value; }
};

struct AsyncWebServerRequest
{
    std::unique_ptr<AsyncWebServerResponse> response;
    AsyncWebServerResponse *beginResponse(int status, const char *type, const char *text)
    {
        return new AsyncWebServerResponse{status, type, text, 0, {}, {}};
    }
    AsyncWebServerResponse *beginResponse(const char *type, size_t length,
                                          std::function<size_t(uint8_t *, size_t, size_t)> fill)
    {
        return new AsyncWebServerResponse{200, type, "", length, fill, {}};
    }
    void send(AsyncWebServerResponse *value)
    {
        assert(!response);
        response.reset(value);
    }
    void send(int status, const char *type, const char *text) { send(beginResponse(status, type, text)); }
};

struct AsyncWebServer
{
    std::map<std::string, std::function<void(AsyncWebServerRequest *)>> routes;
    void on(const char *path, int method, std::function<void(AsyncWebServerRequest *)> handler)
    {
        assert(method == HTTP_GET && routes.emplace(path, std::move(handler)).second);
    }
};
