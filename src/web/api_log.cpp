// Nothing here logs, or the page would feed itself.
#include "api_log.h"
#include "api_reply.h"
#include "json_object.h"
#include "login.h"
#include "app/log_lines.h"
#include "app/power_activity.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <esp_random.h>
#include <memory>
#include <new>

namespace fw::web {
namespace {

// Every line fits, also one whose bytes all need six characters.
constexpr size_t capacity = 4096;
constexpr size_t tail = sizeof("],\"more\":false}");

// 0 for all but a number of 32 bits.
uint32_t numberOf(const char *text)
{
    uint64_t value = 0;
    for (; *text >= '0' && *text <= '9' && value <= UINT32_MAX; ++text)
        value = value * 10 + (*text - '0');
    return *text || value > UINT32_MAX ? 0 : value;
}

void sendLog(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    static const uint32_t start = esp_random();
    const std::shared_ptr<char[]> text(new (std::nothrow) char[capacity]);
    if (!text)
        return sendBusy(request);
    uint32_t after = numberOf(request->arg("after").c_str());

    JsonObject json(text.get(), capacity);
    json.number("start", start);
    json.number("now", millis());
    json.beginList("lines");
    fw::logging::Line line;
    bool more = false;
    while (!more && fw::logging::next(after, line))
    {
        size_t length = line.length;
        while (length && (line.text[length - 1] == '\r' || line.text[length - 1] == '\n'))
            --length;
        const JsonObject::Mark mark = json.mark();
        json.beginRow();
        json.item(static_cast<long long>(line.number));
        json.item(static_cast<long long>(line.atMs));
        json.item(int{line.severity});
        json.item(int{line.times});
        json.itemUtf8(line.text, length);
        json.endRow();
        more = !json.fits() || json.length() + tail > capacity;
        if (more)
            json.back(mark); // It waits for the next request.
        else
            after = line.number;
    }
    json.endList();
    json.flag("more", more);
    const size_t length = json.finish();
    if (!length)
        return sendProblem(request, 500, problems::answerTooLong);
    sendText(request, text, length);
}

} // namespace

void registerLogApi(AsyncWebServer &server)
{
    server.on("/api/v1/log", HTTP_GET, sendLog);
}

} // namespace fw::web
