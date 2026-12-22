#undef NDEBUG
#include "log_page.h"
#include "app/power_activity.h"
#include "config.h"
#include "storage/log_store.h"
#include <ESPAsyncWebServer.h>
#include <cassert>
#include <cstring>
#include <vector>

using namespace fw::storage;

Configuration config{};
void fw::power::noteStandbyActivity() {}

namespace {

std::string rowText(unsigned n)
{
    char time[32];
    std::snprintf(time, sizeof(time), "2026-12-22 10:%02u:%02u,", n / 60 % 60, n % 60);
    return time + std::to_string(n) + "\r\n";
}

void push(LogKind kind, const std::string &header, const std::string &row)
{
    assert(logStore().push(kind, header.data(), header.size(), row.data(), row.size(), 0) ==
           LogStore::Result::Stored);
}

std::unique_ptr<AsyncWebServerRequest> get(std::map<String, String> arguments)
{
    auto request = std::make_unique<AsyncWebServerRequest>();
    request->arguments = std::move(arguments);
    fw::web::handleRamLog(request.get());
    return request;
}

std::string readAll(AsyncWebServerRequest &request, size_t chunk)
{
    std::string out;
    std::vector<uint8_t> buffer(chunk);
    while (const size_t length = request.response->fill(buffer.data(), chunk, out.size()))
    {
        assert(length <= chunk);
        out.append(reinterpret_cast<char *>(buffer.data()), length);
    }
    return out;
}

void transfers()
{
    assert(readAll(*get({{"kind", "wx"}}), 100).empty());

    std::string all = "head\r\n", newest = "head\r\n";
    for (unsigned n = 0; n < 150; ++n)
    {
        push(LogKind::Tracker, "head\r\n", rowText(n));
        all += rowText(n);
        if (n >= 50)
            newest += rowText(n);
    }
    // Any split of the text over the chunks gives the same bytes.
    for (size_t chunk : {1u, 7u, 639u, 5000u, 100000u})
    {
        auto file = get({{"kind", "trk"}, {"download", "1"}});
        assert(file->status == 200 && file->response->type == "text/csv");
        assert(file->response->headers["Content-Disposition"] == "attachment; filename=\"trk-ram.csv\"");
        assert(readAll(*file, chunk) == all);
        file.reset();
        auto view = get({{"kind", "trk"}});
        assert(!view->response->headers.count("Content-Disposition"));
        assert(readAll(*view, chunk) == newest);
    }
}

void refusals()
{
    assert(get({})->status == 404 && get({{"kind", "x"}})->status == 404);
    AsyncWebServerRequest anonymous;
    anonymous.allowed = false;
    anonymous.arguments = {{"kind", "trk"}};
    fw::web::handleRamLog(&anonymous);
    assert(anonymous.status == 401 && !anonymous.response);

    // One at a time. A disconnect in the middle releases the turn.
    auto first = get({{"kind", "trk"}});
    uint8_t part[10];
    assert(first->status == 200 && first->response->fill(part, sizeof(part), 0) == sizeof(part));
    assert(get({{"kind", "trk"}})->status == 503);
    first.reset();
    assert(get({{"kind", "trk"}})->status == 200);

    // A client that has everything but keeps its connection holds no turn, and
    // further calls or its late disconnect do not end the turn of the next one.
    auto done = get({{"kind", "trk"}});
    readAll(*done, 5000);
    auto next = get({{"kind", "trk"}});
    assert(next->status == 200);
    assert(done->response->fill(part, sizeof(part), 0) == 0);
    done.reset();
    assert(get({{"kind", "trk"}})->status == 503);
    assert(next->response->fill(part, sizeof(part), 0) == sizeof(part));
}

// Rows written while a slow client reads push out the ones it wanted. It
// still gets whole rows, none that came later, and the number it missed.
void overtaken()
{
    auto slow = get({{"kind", "trk"}, {"download", "1"}});
    std::string text(10, '\0');
    assert(slow->response->fill(reinterpret_cast<uint8_t *>(&text[0]), 10, 0) == 10);
    for (unsigned n = 150; n < 150 + 2200; ++n)
        push(LogKind::Tracker, "head\r\n", rowText(n));
    text += readAll(*slow, 50);
    assert(text == "head\r\n" + rowText(0) +
                       "# 149 rows were overwritten or cleared during the transfer\r\n");
}

void table()
{
    std::vector<char> html(16384);
    std::strcpy(html.data(), "before");
    push(LogKind::Weather, "wx\r\n", rowText(61));
    push(LogKind::Weather, "wx\r\n", rowText(62));
    fw::web::appendRamLogTable(html.data());
    const std::string text = html.data();
    assert(text.compare(0, 10, "before<br>") == 0 && text.size() < 2500);
    assert(text.find("<td>wx</td><td align=\"right\">2</td><td align=\"center\">2026-12-22 10:01:01</td>"
                     "<td align=\"center\">2026-12-22 10:01:02</td>") != std::string::npos);
    assert(text.find("<td>digi</td><td align=\"right\">0</td><td align=\"center\"></td>") != std::string::npos);
    assert(text.find("/logram?kind=igate&amp;download=1") != std::string::npos);

    // The room it asks for is enough, with some left for longer numbers.
    std::vector<char> tight(fw::web::ramLogTableCapacity);
    fw::web::appendRamLogTable(tight.data());
    assert(std::strlen(tight.data()) < tight.size() - 100 && std::strstr(tight.data(), "</form><br>\n"));
}

} // namespace

int main()
{
    transfers();
    refusals();
    overtaken();
    table();
    std::puts("log page passed");
}
