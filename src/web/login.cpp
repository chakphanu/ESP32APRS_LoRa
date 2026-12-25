#include "login.h"
#include "api_reply.h"
#include "config.h"
#include "login_limit.h"
#include "login_nonces.h"
#include "app/memory_ledger.h"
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
[[maybe_unused]] const bool noted = (fw::memory::noteMemory("Web logins", fw::memory::Kind::Fixed, sizeof(nonces)), true);

// Stale: the password is right, but the nonce is not worth anything any more.
enum class Login : uint8_t { Unknown, None, Wrong, Stale, Good, AfterLogout };

// What a request sends to log in, read once. All that is checked comes from here.
struct Sent
{
    enum class Kind : uint8_t { Unreadable, Digest, Basic };
    Kind kind = Kind::Unreadable;
    const char *text = nullptr; // what follows the name of the scheme
    uint64_t nonce = 0;
    uint32_t count = 0;
    uint32_t login = 0; // The number of this login for the limit.
};

bool isHex(const char *text, size_t length, size_t digits)
{
    if (length != digits)
        return false;
    for (size_t i = 0; i < length; ++i)
        if (!std::isxdigit(uint8_t(text[i])))
            return false;
    return true;
}

// The fields of a Digest login as browsers and curl write them, and nothing else. The library
// cuts the same text at each comma, takes one character off each end of a quoted value and
// takes the last one of two fields, so it only gets what both read in the same way.
bool readDigest(const char *at, Sent &sent, const char *&nonceText)
{
    enum Field : unsigned { Username, Realm, Nonce, Uri, Response, Qop, Nc, Cnonce, Opaque, Algorithm, Fields };
    static constexpr const char *names[Fields] = {"username", "realm", "nonce", "uri", "response",
                                                  "qop", "nc", "cnonce", "opaque", "algorithm"};
    constexpr unsigned needed = (1u << Opaque) - 1;
    unsigned seen = 0;
    for (;;)
    {
        const size_t length = std::strcspn(at, "=");
        unsigned field = 0;
        while (field < Fields && (std::strlen(names[field]) != length || std::strncmp(at, names[field], length)))
            ++field;
        if (field == Fields || at[length] != '=' || (seen & 1u << field))
            return false;
        seen |= 1u << field;
        at += length + 1;
        const bool quoted = *at == '"';
        at += quoted;
        const char *value = at;
        const size_t size = std::strcspn(at, quoted ? "\"," : "\", \t");
        at += size;
        if (quoted && *at++ != '"')
            return false;
        if (field == Nonce)
        {
            if (!isHex(value, size, 16))
                return false;
            sent.nonce = std::strtoull(value, nullptr, 16);
            nonceText = value;
        }
        if (field == Nc)
        {
            if (quoted || !isHex(value, size, 8))
                return false;
            sent.count = std::strtoul(value, nullptr, 16);
        }
        if (!*at)
            return (seen & needed) == needed;
        if (at[0] != ',' || at[1] != ' ')
            return false;
        at += 2;
    }
}

uint32_t numberOf(const char *text, size_t length)
{
    uint32_t hash = 2166136261u; // FNV-1a
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ uint8_t(text[i])) * 16777619u;
    return hash;
}

// False if the request has no login.
bool readLogin(AsyncWebServerRequest *request, Sent &sent)
{
    const char *header = nullptr;
    unsigned headers = 0;
    for (size_t i = 0; i < request->headers(); ++i)
    {
        const AsyncWebHeader *one = request->getHeader(i);
        if (!strcasecmp(one->name().c_str(), "Authorization"))
        {
            header = one->value().c_str();
            ++headers;
        }
    }
    if (!headers)
        return false;
    // A client that sends the password itself always sends the same.
    const char *own = header;
    size_t length = std::strlen(header);
    if (headers == 1 && !std::strncmp(header, "Digest ", 7))
    {
        const char *nonce = nullptr;
        if (readDigest(header + 7, sent, nonce))
        {
            sent.kind = Sent::Kind::Digest;
            sent.text = header + 7;
            own = nonce;
            length = 16;
        }
    }
    else if (headers == 1 && !std::strncmp(header, "Basic ", 6))
    {
        sent.kind = Sent::Kind::Basic;
        sent.text = header + 6;
    }
    sent.login = numberOf(own, length);
    return true;
}

uint32_t addressOf(AsyncWebServerRequest *request)
{
    return request->client() ? uint32_t(request->client()->remoteIP()) : 0;
}

Login check(AsyncWebServerRequest *request)
{
    // The first request of a browser has no login yet. That is no attempt.
    Sent sent;
    if (!readLogin(request, sent))
        return Login::None;
    const uint32_t address = addressOf(request), now = millis();
    if (limit.wait(address, sent.login, now))
        return Login::Wrong;
    const bool digest = sent.kind == Sent::Kind::Digest;
    // The header is only good for the address and the method that it was made for. Never
    // request->authenticate(): it reads the headers in its own way and checks no uri or count.
    const bool right = digest
        ? checkDigestAuthentication(sent.text, request->methodToString(), config.http_username, config.http_password,
                                    realm, false, nullptr, nullptr, request->target().c_str())
        : sent.kind == Sent::Kind::Basic && checkBasicAuthentication(sent.text, config.http_username, config.http_password);
    if (!right)
    {
        limit.wrong(address, sent.login, now);
        return Login::Wrong;
    }
    const auto use = digest ? nonces.use(sent.nonce, sent.count, address, now) : LoginNonces::Use::Good;
    if (use == LoginNonces::Use::Refused)
        return Login::Stale;
    limit.right(address, sent.login, now);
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
    Sent sent;
    const uint32_t wait = login == Login::Wrong && readLogin(request, sent)
        ? limit.wait(addressOf(request), sent.login, millis()) : 0;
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
