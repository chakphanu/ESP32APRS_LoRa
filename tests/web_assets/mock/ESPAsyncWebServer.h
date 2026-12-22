#pragma once

#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>

using String = std::string;
constexpr int HTTP_GET = 1;

struct AsyncWebHeader
{
    String text;
    const String &value() const { return text; }
};

struct AsyncWebServerResponse
{
    int status;
    String type;
    const uint8_t *data;
    size_t size;
    std::map<String, String> headers;
    void addHeader(const String &name, const String &value) { assert(headers.emplace(name, value).second); }
};

struct AsyncWebServerRequest
{
    std::map<String, AsyncWebHeader> headers;
    std::unique_ptr<AsyncWebServerResponse> response;
    unsigned sent = 0;

    const AsyncWebHeader *getHeader(const String &name) const
    {
        const auto found = headers.find(name);
        return found == headers.end() ? nullptr : &found->second;
    }
    AsyncWebServerResponse *begin(int status, const String &type, const uint8_t *data, size_t size)
    {
        assert(!response);
        response.reset(new AsyncWebServerResponse{status, type, data, size, {}});
        return response.get();
    }
    AsyncWebServerResponse *beginResponse(int status) { return begin(status, "", nullptr, 0); }
    AsyncWebServerResponse *beginResponse_P(int status, const String &type, const uint8_t *data, size_t size)
    {
        return begin(status, type, data, size);
    }
    void send(AsyncWebServerResponse *value)
    {
        assert(value == response.get());
        ++sent;
    }
};

struct AsyncWebServer
{
    std::map<String, std::function<void(AsyncWebServerRequest *)>> routes;
    void on(const char *path, int method, std::function<void(AsyncWebServerRequest *)> handler)
    {
        assert(method == HTTP_GET && routes.emplace(path, std::move(handler)).second);
    }
};
