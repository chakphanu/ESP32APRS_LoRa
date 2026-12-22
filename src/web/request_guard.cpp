#include "request_guard.h"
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

enum class Refusal { None, OtherSite, ChangeByGet };

Refusal refusal(AsyncWebServerRequest *request)
{
    // An unknown method reaches the handlers too, so it counts as a change.
    if (request->method() == HTTP_GET)
        return request->args() == 0 || readsQuery(request->url().c_str()) ? Refusal::None : Refusal::ChangeByGet;
    const RequestSource source{request->host().c_str(), headerText(request, "Origin"),
                               headerText(request, "Sec-Fetch-Site"), headerText(request, "Referer")};
    return fromOwnSite(source) ? Refusal::None : Refusal::OtherSite;
}

// The first handler. It takes the requests to refuse, so neither their upload
// nor their body reaches a route.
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
        if (refusal(request) == Refusal::OtherSite)
            return request->send(403, "text/plain", "Refused: the request comes from another site");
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
