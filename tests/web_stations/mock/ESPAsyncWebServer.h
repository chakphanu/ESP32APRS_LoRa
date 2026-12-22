#pragma once
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <string>

constexpr int HTTP_GET = 1;

struct AsyncWebServerResponse
{
    int status;
    std::string text;
    std::function<size_t(uint8_t *, size_t, size_t)> fill;
    void addHeader(const char *, const char *) {}
};
struct Argument
{
    std::string text;
    int toInt() const { return std::atoi(text.c_str()); }
};
struct AsyncWebServerRequest
{
    std::string row;
    std::unique_ptr<AsyncWebServerResponse> response;
    bool hasArg(const char *) const { return !row.empty(); }
    Argument arg(const char *) const { return {row}; }
    AsyncWebServerResponse *beginResponse(int status, const char *, const char *text) { return new AsyncWebServerResponse{status, text, {}}; }
    AsyncWebServerResponse *beginResponse(const char *, size_t, std::function<size_t(uint8_t *, size_t, size_t)> fill) { return new AsyncWebServerResponse{200, "", fill}; }
    AsyncWebServerResponse *beginChunkedResponse(const char *, std::function<size_t(uint8_t *, size_t, size_t)> fill) { return new AsyncWebServerResponse{200, "", fill}; }
    void send(AsyncWebServerResponse *value) { response.reset(value); }
};
struct AsyncWebServer
{
    std::map<std::string, std::function<void(AsyncWebServerRequest *)>> routes;
    void on(const char *path, int method, std::function<void(AsyncWebServerRequest *)> handler)
    {
        assert(method == HTTP_GET && routes.emplace(path, std::move(handler)).second);
    }
};
