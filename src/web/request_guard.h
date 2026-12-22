#pragma once

class AsyncWebServer;

namespace fw::web {

// What a browser says about the page that sends a request. A missing header is
// nullptr.
struct RequestSource
{
    const char *host;
    const char *origin;
    const char *fetchSite;
    const char *referer;
};

// False when the browser names another site. A client that names none, such as
// curl or a script, is accepted here and still has to log in.
bool fromOwnSite(const RequestSource &source);

// The only paths that read arguments of a GET. They change nothing.
bool readsQuery(const char *path);

// Refuse, for every route added later, a request from another site, a change
// asked for by GET, and a change without login. The browser adds the saved login
// to the first two, and a link or an image on another page sends a GET without
// saying where it comes from. A refused body is not stored.
void guardRequests(AsyncWebServer &server);

} // namespace fw::web
