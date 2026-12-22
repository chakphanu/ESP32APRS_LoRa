#pragma once

#include <Arduino.h>
#include <functional>
#include <map>
#include <memory>

using AwsResponseFiller = std::function<size_t(uint8_t *, size_t, size_t)>;

struct AsyncWebServerResponse {
    String type;
    AwsResponseFiller fill;
    std::map<String, String> headers;
    void addHeader(const String &name, const String &value) { headers[name] = value; }
};

// Destroying the request, as a disconnect does, frees its response.
struct AsyncWebServerRequest {
    std::map<String, String> arguments;
    bool allowed = true;
    int status = 0;
    String body;
    std::unique_ptr<AsyncWebServerResponse> pending, response;

    bool authenticate(const char *, const char *) { return allowed; }
    void requestAuthentication() { status = 401; }
    bool hasArg(const char *name) const { return arguments.count(name) != 0; }
    String arg(const char *name) const { return arguments.at(name); }
    void send(int code, const String &, const String &text)
    {
        status = code;
        body = text;
    }
    AsyncWebServerResponse *beginChunkedResponse(const String &type, AwsResponseFiller fill)
    {
        pending.reset(new AsyncWebServerResponse{type, std::move(fill), {}});
        return pending.get();
    }
    void send(AsyncWebServerResponse *value)
    {
        status = value == pending.get() ? 200 : -1;
        response = std::move(pending);
    }
};
