// The page of an old handler lives until its response has sent the last byte.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>

static char *live;
static unsigned releases;
static void releasePage(void *p)
{
    assert(p && p == live);
    live = nullptr;
    ++releases;
    free(p);
}
using Fill = std::function<size_t(uint8_t *, size_t, size_t)>;
struct AsyncWebServerResponse {
    size_t length;
    Fill fill;
};
struct AsyncWebServerRequest {
    AsyncWebServerResponse *beginResponse(const std::string &type, size_t n, Fill f)
    {
        assert(type == "text/html");
        return new AsyncWebServerResponse{n, f};
    }
};
#define free(p) releasePage(p)
#include "response.inc"
#undef free

int main()
{
    AsyncWebServerRequest request;
    for (const size_t size : {size_t(0), size_t(1), size_t(137), size_t(21924)})
        for (const bool disconnect : {false, true})
        {
            std::string expected;
            for (size_t i = 0; i < size; ++i)
                expected += static_cast<char>('a' + i % 23);
            const unsigned before = releases;
            live = strdup(expected.c_str());
            std::unique_ptr<AsyncWebServerResponse> response(beginHtmlResponse(&request, live, size));
            assert(response && response->length == size && live);
            uint8_t chunk[137];
            std::string body;
            while (body.size() < size)
            {
                const size_t n = response->fill(chunk, sizeof(chunk), body.size());
                assert(n && n <= sizeof(chunk));
                body.append(reinterpret_cast<char *>(chunk), n);
                if (disconnect)
                    break;
            }
            assert(live && body == expected.substr(0, body.size()));
            if (!disconnect)
                assert(body == expected && !response->fill(chunk, sizeof(chunk), body.size()));
            response.reset();
            assert(!live && releases == before + 1);
        }
    assert(!beginHtmlResponse(&request, nullptr, 0));
    puts("HTML response passed: completion, disconnect and no memory");
}
