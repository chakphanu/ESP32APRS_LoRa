#include "login.h"
#include "api_reply.h"
#include "config.h"
#include "login_limit.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <WebAuthentication.h>
#include <cstring>

namespace fw::web {
namespace {

// All requests come from the AsyncTCP task, so these need no lock.
LoginLimit limit;
// A request asks several times and counts once.
AsyncWebServerRequest *known = nullptr;
bool knownResult = false;

// A browser keeps the nonce of the device for all requests of one login. A client that
// sends the password itself always sends the same.
uint32_t loginOf(const char *header)
{
    size_t length = std::strlen(header);
    if (const char *nonce = std::strstr(header, " nonce=\""))
    {
        header = nonce + 8;
        length = std::strcspn(header, "\"");
    }
    uint32_t hash = 2166136261u; // FNV-1a
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ uint8_t(header[i])) * 16777619u;
    return hash;
}

const char *sentLogin(AsyncWebServerRequest *request)
{
    const AsyncWebHeader *header = request->getHeader("Authorization");
    return header ? header->value().c_str() : nullptr;
}

uint32_t addressOf(AsyncWebServerRequest *request)
{
    return request->client() ? uint32_t(request->client()->remoteIP()) : 0;
}

bool check(AsyncWebServerRequest *request)
{
    // The first request of a browser has no login yet. That is no attempt.
    const char *header = sentLogin(request);
    if (!header)
        return false;
    const uint32_t address = addressOf(request), login = loginOf(header), now = millis();
    if (limit.wait(address, login, now))
        return false;
    const bool good = request->authenticate(config.http_username, config.http_password);
    if (good)
        limit.right(address, login, now);
    else
        limit.wrong(address, login, now);
    return good;
}

} // namespace

bool loggedIn(AsyncWebServerRequest *request)
{
    if (known != request)
    {
        knownResult = check(request);
        known = request;
    }
    return knownResult;
}

void askLogin(AsyncWebServerRequest *request)
{
    const char *header = sentLogin(request);
    const uint32_t wait = header ? limit.wait(addressOf(request), loginOf(header), millis()) : 0;
    if (!wait)
        return request->requestAuthentication();
    const unsigned seconds = (wait + 999) / 1000;
    char text[112];
    snprintf(text, sizeof(text), "{\"error\":\"Too many wrong passwords. Try again in %u s\",\"code\":\"login_wait\",\"seconds\":%u}", seconds, seconds);
    AsyncWebServerResponse *response = request->beginResponse(429, "application/json", text);
    snprintf(text, sizeof(text), "%u", seconds);
    response->addHeader("Retry-After", text);
    request->send(response);
}

void endLogin(AsyncWebServerRequest *request)
{
    static struct
    {
        uint32_t address, login;
        bool set;
    } last = {};
    if (const char *header = sentLogin(request))
    {
        const uint32_t address = addressOf(request), login = loginOf(header);
        if (last.set && last.address == address && last.login != login && loggedIn(request))
        {
            last = {};
            return request->redirect("/");
        }
        last = {address, login, true};
    }
    AsyncWebServerResponse *response = request->beginResponse(401, "text/html", "<p>You are logged out. <a href=\"/\">Back to the pages</a></p>");
    String challenge = "Digest ";
    challenge.concat(requestDigestAuthentication(nullptr));
    response->addHeader("WWW-Authenticate", challenge);
    request->send(response);
}

void newRequest(AsyncWebServerRequest *request)
{
    if (known == request)
        known = nullptr;
}

} // namespace fw::web
