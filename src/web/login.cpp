#include "login.h"
#include "api_reply.h"
#include "config.h"
#include "login_limit.h"
#include "login_nonces.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <WebAuthentication.h>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <esp_random.h>
#include <strings.h>

namespace fw::web {
namespace {

constexpr char realm[] = "asyncesp";

// All requests come from the AsyncTCP task, so these need no lock.
LoginLimit limit;
LoginNonces nonces;

// Stale: the password is right, but the nonce is not worth anything any more.
enum class Login : uint8_t { Unknown, None, Wrong, Stale, Good, AfterLogout };

// The value of a field of the header, or nullptr if it is not there or there twice. The library
// takes the last one of two, so a second nc in front of an overheard one would pass for a new one.
const char *fieldOf(const char *header, const char *name)
{
    const size_t length = std::strlen(name);
    const char *value = nullptr;
    for (const char *at = header; (at = std::strstr(at, name)); at += length)
    {
        if (at[length] != '=' || (at != header && std::isalnum(uint8_t(at[-1]))))
            continue;
        if (value)
            return nullptr;
        value = at + length + 1;
    }
    return value && *value == '"' ? value + 1 : value;
}

uint64_t nonceOf(const char *header)
{
    const char *nonce = fieldOf(header, "nonce");
    return nonce ? std::strtoull(nonce, nullptr, 16) : 0;
}

// The number of one login for the limit. A client that sends the password itself always
// sends the same.
uint32_t loginOf(const char *header)
{
    size_t length = std::strlen(header);
    if (const char *nonce = fieldOf(header, "nonce"))
    {
        header = nonce;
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

Login check(AsyncWebServerRequest *request)
{
    // The first request of a browser has no login yet. That is no attempt.
    const char *header = sentLogin(request);
    if (!header)
        return Login::None;
    const uint32_t address = addressOf(request), login = loginOf(header), now = millis();
    if (limit.wait(address, login, now))
        return Login::Wrong;
    const bool digest = !strncasecmp(header, "Digest ", 7);
    const char *count = digest ? fieldOf(header, "nc") : nullptr;
    // The header is only good for the address and the method that it was made for.
    const bool right = digest
        ? count && checkDigestAuthentication(header + 7, request->methodToString(), config.http_username, config.http_password,
                                             realm, false, nullptr, nullptr, request->target().c_str())
        : request->authenticate(config.http_username, config.http_password);
    if (!right)
    {
        limit.wrong(address, login, now);
        return Login::Wrong;
    }
    const auto use = digest ? nonces.use(nonceOf(header), std::strtoul(count, nullptr, 16), address, now) : LoginNonces::Use::Good;
    if (use == LoginNonces::Use::Refused)
        return Login::Stale;
    limit.right(address, login, now);
    return use == LoginNonces::Use::AfterLogout ? Login::AfterLogout : Login::Good;
}

Login loginBy(AsyncWebServerRequest *request)
{
    // A request asks several times, also after others came in between, and counts once.
    if (Login(request->login) == Login::Unknown)
        request->login = uint8_t(check(request));
    return Login(request->login);
}

// With stale the browser takes the new nonce and the password that it knows, and asks nobody.
void challenge(AsyncWebServerRequest *request, bool stale, bool logout, const char *page)
{
    uint64_t id;
    do
        id = uint64_t(esp_random()) << 32 | esp_random();
    while (!id);
    nonces.give(id, millis(), logout);
    char text[96];
    snprintf(text, sizeof(text), "Digest realm=\"%s\", qop=\"auth\", nonce=\"%08x%08x\"%s", realm,
             unsigned(id >> 32), unsigned(id), stale ? ", stale=true" : "");
    AsyncWebServerResponse *response = request->beginResponse(401, "text/html", page);
    response->addHeader("WWW-Authenticate", text);
    request->send(response);
}

} // namespace

bool loggedIn(AsyncWebServerRequest *request)
{
    const Login login = loginBy(request);
    return login == Login::Good || login == Login::AfterLogout;
}

void askLogin(AsyncWebServerRequest *request)
{
    const Login login = loginBy(request);
    const char *header = login == Login::Wrong ? sentLogin(request) : nullptr;
    const uint32_t wait = header ? limit.wait(addressOf(request), loginOf(header), millis()) : 0;
    if (!wait)
        return challenge(request, login == Login::Stale, false, "");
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
    const Login login = loginBy(request);
    // Somebody has entered the password again at the question that the answer below makes.
    if (login == Login::AfterLogout)
        return request->redirect("/");
    if (login == Login::Good)
        nonces.remove(addressOf(request));
    // Never as stale, or the browser would log in again by itself. It may come without its login
    // and send that at once when it is asked. Only the refusal of that one makes it forget.
    challenge(request, false, login != Login::None, "<p>You are logged out. <a href=\"/\">Back to the pages</a></p>");
}

} // namespace fw::web
