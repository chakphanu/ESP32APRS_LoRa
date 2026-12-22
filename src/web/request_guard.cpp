#include "request_guard.h"
#include "login.h"
#include <ESPAsyncWebServer.h>
#include <cstring>
#include <strings.h>

namespace fw::web {
namespace {

// Compare the host and port of an address with the Host header. Both leave out
// the default port.
bool namesHost(const char *address, const char *host)
{
    const char *start = std::strstr(address, "://");
    if (!start || !host || !*host)
        return false;
    start += 3;
    const size_t length = std::strcspn(start, "/?#");
    return length == std::strlen(host) && strncasecmp(start, host, length) == 0;
}

const char *headerText(AsyncWebServerRequest *request, const char *name)
{
    const AsyncWebHeader *header = request->getHeader(name);
    return header ? header->value().c_str() : nullptr;
}

// The messages in the chat, also those that the device has decrypted. The library
// serves an event stream itself, so its route cannot check the login.
bool privateStream(const char *path)
{
    return !std::strcmp(path, "/eventMsg");
}

enum class Refusal { None, OtherSite, ChangeByGet, NoLogin };

Refusal refusal(AsyncWebServerRequest *request)
{
    // An unknown method reaches the handlers too, so it counts as a change. The
    // library reads the form in a body of a GET as well, so a GET must have none.
    if (request->method() == HTTP_GET)
    {
        const bool reads = request->args() == 0 || readsQuery(request->url().c_str());
        if (!reads || request->contentLength())
            return Refusal::ChangeByGet;
        return privateStream(request->url().c_str()) && !loggedIn(request) ? Refusal::NoLogin : Refusal::None;
    }
    const RequestSource source{request->host().c_str(), headerText(request, "Origin"),
                               headerText(request, "Sec-Fetch-Site"), headerText(request, "Referer")};
    if (!fromOwnSite(source))
        return Refusal::OtherSite;
    return loggedIn(request) ? Refusal::None : Refusal::NoLogin;
}

// The first handler, asked when the headers are complete. It takes the requests
// to refuse, so neither their upload nor their body reaches a route. The library
// drops a body that belongs to this handler. For a route it keeps every field in
// the heap without a limit, before the route can check the login.
class RequestGuard : public AsyncWebHandler
{
public:
    bool canHandle(AsyncWebServerRequest *request) override
    {
        if (refusal(request) == Refusal::None)
            return false;
        request->addInterestingHeader("ANY");
        return true;
    }

    void handleRequest(AsyncWebServerRequest *request) override
    {
        const Refusal reason = refusal(request);
        if (reason == Refusal::OtherSite)
            return request->send(403, "text/plain", "Refused: the request comes from another site");
        if (reason == Refusal::NoLogin)
            return request->requestAuthentication();
        AsyncWebServerResponse *response =
            request->beginResponse(405, "text/plain", "Refused: send changes with POST");
        response->addHeader("Allow", "POST");
        request->send(response);
    }
};

} // namespace

bool fromOwnSite(const RequestSource &source)
{
    if (source.origin)
        return namesHost(source.origin, source.host);
    if (source.fetchSite)
        return !std::strcmp(source.fetchSite, "same-origin") || !std::strcmp(source.fetchSite, "none");
    return !source.referer || namesHost(source.referer, source.host);
}

bool readsQuery(const char *path)
{
    for (const char *known : {"/", "/app", "/aprsinfo", "/symbol", "/download", "/logram"})
        if (!std::strcmp(path, known))
            return true;
    return !std::strncmp(path, "/api/", 5);
}

void guardRequests(AsyncWebServer &server)
{
    server.addHandler(new RequestGuard);
}

} // namespace fw::web
