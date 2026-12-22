#pragma once

#include <cstddef>
#include <cstdint>

class AsyncWebServer;

namespace fw::web {

// One file of web/, packed by tools/web_assets.py. All of it stays in Flash.
struct Asset
{
    const char *path;
    const char *type;
    const char *etag; // weak, from the content before gzip
    const uint8_t *data;
    size_t size;
};

// Serve every packed file. The browser keeps its copy and asks each time if it
// is still current, so a page after a firmware update never uses an old one.
void registerAssets(AsyncWebServer &server);

} // namespace fw::web
