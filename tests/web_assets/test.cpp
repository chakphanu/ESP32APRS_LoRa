#include "assets.h"
#include <ESPAsyncWebServer.h>
#include <cstdio>
#include <fstream>

// Read-only data of the program, which is Flash on the device. A response must
// point there instead of holding a copy.
extern "C" const char __executable_start, __data_start;

static void readOnly(const uint8_t *data)
{
    const char *at = reinterpret_cast<const char *>(data);
    assert(at > &__executable_start && at < &__data_start);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    AsyncWebServer server;
    fw::web::registerAssets(server);
    assert(!server.routes.empty());

    unsigned pages = 0;
    for (const auto &route : server.routes)
    {
        AsyncWebServerRequest first;
        route.second(&first);
        const auto &full = *first.response;
        assert(first.sent == 1 && full.status == 200 && full.size > 0 && !full.type.empty());
        const bool page = full.type == "text/html";
        pages += page;
        assert(full.headers.size() == 3U + page && (!page || full.headers.at("X-Frame-Options") == "DENY") && full.headers.at("Content-Encoding") == "gzip");
        assert(full.headers.at("Cache-Control") == "no-cache");
        const String etag = full.headers.at("ETag");
        assert(etag.size() == 20 && etag.compare(0, 3, "W/\"") == 0 && etag.back() == '"');
        readOnly(full.data);

        for (const String &known : {etag, etag.substr(2), "\"other\", " + etag})
        {
            AsyncWebServerRequest again;
            again.headers["If-None-Match"] = {known};
            route.second(&again);
            const auto &same = *again.response;
            assert(again.sent == 1 && same.status == 304 && !same.data && !same.size);
            assert(same.headers.size() == 2 && same.headers.at("ETag") == etag);
            assert(same.headers.at("Cache-Control") == "no-cache");
        }
        for (const String &old : {String(), String("W/\"0123456789abcdef\""), String("\"\"")})
        {
            AsyncWebServerRequest changed;
            changed.headers["If-None-Match"] = {old};
            route.second(&changed);
            assert(changed.response->status == 200 && changed.response->data == full.data);
        }

        // run.sh compares what a browser gets with web/.
        std::ofstream(argv[1] + route.first, std::ios::binary)
            .write(reinterpret_cast<const char *>(full.data), full.size);
        std::ofstream(argv[1] + route.first + ".headers") << full.type << '\n' << etag << '\n';
    }
    assert(pages == 1);
    std::printf("Web asset responses passed, %zu files\n", server.routes.size());
}
