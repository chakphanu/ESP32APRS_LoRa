#pragma once

#include <Arduino.h>
#include <functional>
#include <map>
#include <vector>

enum { HTTP_GET = 1, HTTP_POST = 2 };

struct AsyncWebServerResponse {
    std::map<String, String> headers;
    void addHeader(const char *name, const char *value) { headers[name] = value; }
};

struct AsyncWebServerRequest {
    int verb = HTTP_GET;
    std::vector<std::pair<String, String>> values;
    int status = 0;
    AsyncWebServerResponse response;

    int method() const { return verb; }
    bool authenticate(const char *, const char *) { return true; }
    void requestAuthentication() { status = 401; }
    size_t args() const { return values.size(); }
    String argName(size_t i) const { return values.at(i).first; }
    String arg(size_t i) const { return values.at(i).second; }
    String arg(const char *name) const
    {
        for (const auto &value : values)
            if (value.first == name)
                return value.second;
        return "";
    }
    bool hasArg(const char *name) const
    {
        for (const auto &value : values)
            if (value.first == name)
                return true;
        return false;
    }
    void send(int code, const char *, const char *) { status = code; }
    void send_P(int code, const char *, const char *) { status = code; }
    void send(AsyncWebServerResponse *) { status = 200; }
    template <class F> AsyncWebServerResponse *beginResponse(F &, const String &, const String &, bool)
    {
        return &response;
    }
    // Used by the log transfer only, which has its own test.
    AsyncWebServerResponse *beginChunkedResponse(const char *,
                                                 std::function<size_t(uint8_t *, size_t, size_t)>)
    {
        return nullptr;
    }
};
