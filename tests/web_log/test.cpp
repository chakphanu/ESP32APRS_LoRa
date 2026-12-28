#include "api_log.h"
#include "app/log_lines.h"
#include "app/power_activity.h"
#include "config.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

Configuration config;
static AsyncWebServer &server = *new AsyncWebServer(80);
static const std::string login = "Authorization: Basic good\r\n";
static unsigned awake = 0;
static bool noMemory = false;

void fw::power::noteStandbyActivity() { ++awake; }
bool checkBasicAuthentication(const char *hash, const char *, const char *) { return !std::strcmp(hash, "good"); }
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return ""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

// The buffer of an answer is the only block of this size.
void *operator new[](std::size_t size, const std::nothrow_t &) noexcept
{
    if (noMemory && size == 4096)
        return nullptr;
    try
    {
        return ::operator new[](size);
    }
    catch (const std::bad_alloc &)
    {
        return nullptr;
    }
}

extern "C" int log_printfv(const char *format, va_list arguments) { return vsnprintf(nullptr, 0, format, arguments); }
extern "C" int __wrap_log_printf(const char *format, ...);

static std::string headers;

static std::string talk(const std::string &start, const std::string &more = login)
{
    auto *client = new AsyncClient;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::string text = start + " HTTP/1.1\r\nHost: a\r\n" + more + "\r\n";
    client->receive(&text[0], text.size());
    for (int i = 0; i < 1000 && AsyncClient::alive; ++i)
        client->acknowledge();
    if (AsyncClient::alive)
        client->close();
    const std::string &all = AsyncClient::output;
    const size_t end = all.find("\r\n\r\n");
    headers = all.substr(0, end);
    const std::string content = all.substr(end + 4);
    if (!content.empty() && content[0] == '{')
        printf("%s\n", content.c_str());
    return all.substr(9, 3) + " " + content;
}
static std::string get(const std::string &after = "") { return talk("GET /api/v1/log" + after); }
static bool has(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

struct Row
{
    unsigned long number, ms;
    int severity, times;
    std::string text; // as in the JSON
};

// The rows of an answer, and whether there are more.
static std::vector<Row> rows(const std::string &answer, bool &more)
{
    assert(answer.rfind("200 {\"start\":", 0) == 0 && answer.size() - 4 < 4096);
    std::vector<Row> out;
    size_t at = answer.find("\"lines\":[");
    assert(at != std::string::npos);
    at += 9;
    while (answer[at] != ']')
    {
        at += answer[at] == ',';
        Row row;
        int used = 0;
        assert(sscanf(answer.c_str() + at, "[%lu,%lu,%d,%d,\"%n", &row.number, &row.ms, &row.severity, &row.times, &used) == 4);
        assert(used);
        at += used;
        for (; answer[at] != '"'; ++at)
        {
            if (answer[at] == '\\')
                row.text += answer[at++];
            row.text += answer[at];
        }
        assert(answer.compare(at, 2, "\"]") == 0);
        at += 2;
        out.push_back(row);
    }
    assert(answer.compare(at, std::string::npos, "],\"more\":true}") == 0 ||
           answer.compare(at, std::string::npos, "],\"more\":false}") == 0);
    more = has(answer.substr(at), "true");
    return out;
}
static std::vector<Row> rows(const std::string &answer)
{
    bool more = false;
    const std::vector<Row> out = rows(answer, more);
    assert(!more);
    return out;
}

static void testLogin()
{
    __wrap_log_printf("[%6u][E][a.cpp:1] f(): secret net\r\n", 1u);
    for (const char *path : {"/api/v1/log", "/api/v1/log?after=0"})
    {
        const std::string answer = talk(std::string("GET ") + path, "");
        assert(answer.substr(0, 3) == "401" && !has(answer, "secret"));
    }
    assert(talk("GET /api/v1/log", "Authorization: Basic bad\r\n").substr(0, 3) == "401" && !awake);
}

static void testAfter()
{
    testTime = 5000;
    __wrap_log_printf("[%6u][W][a.cpp:2] f(): two\r\n", 2u);
    testTime = 6000;
    __wrap_log_printf("[%6u][D][a.cpp:3] f(): three\r\n", 3u);
    testTime = 7000;
    const std::string all = get();
    assert(has(headers, "Cache-Control: no-store") && has(headers, "application/json") && has(all, ",\"now\":7000,"));
    std::vector<Row> got = rows(all);
    assert(got.size() == 3 && got[0].number == 1 && got[0].severity == 3 && got[0].text == "[     1][E][a.cpp:1] f(): secret net");
    assert(got[1].number == 2 && got[1].ms == 5000 && got[1].severity == 4);
    assert(got[2].number == 3 && got[2].ms == 6000 && got[2].severity == 7);
    assert(awake);
    // The same start in every answer, and not 0.
    unsigned long start, again;
    assert(sscanf(all.c_str(), "200 {\"start\":%lu", &start) == 1 && start);
    assert(sscanf(get("?after=2").c_str(), "200 {\"start\":%lu", &again) == 1 && again == start);

    got = rows(get("?after=2"));
    assert(got.size() == 1 && got[0].number == 3);
    assert(rows(get("?after=3")).empty() && rows(get("?after=4294967295")).empty());
    for (const char *bad : {"", "x", "-1", "1x", "1.5", "%201", "4294967296", "99999999999999999999999"})
        assert(rows(get(std::string("?after=") + bad)).size() == 3);
    assert(rows(get("?other=2")).size() == 3);
    // The page does not feed itself.
    assert(fw::logging::newest() == 3);
}

// Only a line with a level is kept, so each has the shortest one in front.
static const std::string level = "[][I]";

static std::string last(const char *text, size_t length)
{
    __wrap_log_printf("[][I]%.*s", int(length), text);
    const std::vector<Row> got = rows(get("?after=" + std::to_string(fw::logging::newest() - 1)));
    assert(got.size() == 1 && got[0].text.compare(0, level.size(), level) == 0);
    return got[0].text.substr(level.size());
}
static std::string last(const std::string &text) { return last(text.data(), text.size()); }

static void testEscaping()
{
    assert(last("say \"a\\b\"\r\n") == "say \\\"a\\\\b\\\"");
    assert(last("a\tb\x1b[0m\x01\x7f\n") == "a\\u0009b\\u001b[0m\\u0001\x7f");
    assert(last("\r\n").empty());
    // Thai and four bytes pass.
    assert(last("\xe0\xb8\x81 \xc2\xb0 \xf0\x9f\x93\xa1 \xf4\x8f\xbf\xbf") == "\xe0\xb8\x81 \xc2\xb0 \xf0\x9f\x93\xa1 \xf4\x8f\xbf\xbf");
    // What is no UTF-8: a byte alone, too long, a surrogate, above U+10FFFF, cut at the end.
    const std::string bad = "\\ufffd";
    assert(last("\xe9t\x80\xff") == bad + "t" + bad + bad);
    assert(last("\xc0\xaf") == bad + bad && last("\xe0\x80\xaf") == bad + bad + bad);
    assert(last("\xed\xa0\x80") == bad + bad + bad && last("\xf4\x90\x80\x80") == bad + bad + bad + bad);
    assert(last("x\xe0\xb8") == "x" + bad + bad && last("\xe0\xb8x") == bad + bad + "x");
}

// Lines that do not fit wait, and none is cut.
static void testMore()
{
    const unsigned long before = fw::logging::newest();
    const std::string bytes(223 - level.size(), '\x01');
    for (int i = 0; i < 24; ++i)
        __wrap_log_printf("[][I]%s", bytes.c_str());
    std::string whole = level;
    for (size_t i = 0; i < bytes.size(); ++i)
        whole += "\\u0001";
    unsigned long after = before;
    unsigned count = 0, requests = 0;
    for (bool more = true; more; ++requests)
    {
        for (const Row &row : rows(get("?after=" + std::to_string(after)), more))
        {
            assert(row.number == after + 1 && row.text == whole);
            after = row.number;
            ++count;
        }
    }
    assert(count == 24 && requests == 8);

    // Many short ones fill the answer as well.
    for (int i = 0; i < 24; ++i)
        __wrap_log_printf("[][I]%0195d", i);
    bool more = false;
    const std::vector<Row> first = rows(get("?after=" + std::to_string(after)), more);
    assert(more && first.size() > 10 && first.size() < 24 && first.back().text.size() == 200);
}

// An error that debug lines have pushed out stands before them, and the numbers rise.
static void testImportant()
{
    __wrap_log_printf("[%6u][E][a.cpp:4] f(): old error\r\n", 4u);
    const unsigned long error = fw::logging::newest();
    for (int i = 0; i < 30; ++i)
        __wrap_log_printf("[%6u][D][a.cpp:5] f(): %d\r\n", 5u, i);
    bool more = false;
    const std::vector<Row> got = rows(get("?after=" + std::to_string(error - 1)), more);
    assert(!more && got.size() == 25 && got[0].number == error && got[0].severity == 3 && has(got[0].text, "old error"));
    for (size_t i = 1; i < got.size(); ++i)
        assert(got[i].number == error + 6 + i);
}

// A repeated error stands once among the important lines, with its count.
static void testTimes()
{
    const unsigned long before = fw::logging::newest();
    for (unsigned i = 0; i < 3; ++i)
        __wrap_log_printf("[%6u][E][a.cpp:6] f(): again\r\n", 100u + i);
    std::vector<Row> got = rows(get("?after=" + std::to_string(before)));
    assert(got.size() == 3 && got[0].times == 1 && got[1].times == 2 && got[2].times == 3);
    for (int i = 0; i < 24; ++i)
        __wrap_log_printf("[%6u][D][a.cpp:7] f(): flood\r\n", 200u);
    bool more = false;
    got = rows(get("?after=" + std::to_string(before)), more);
    assert(got.size() == 25 && got[0].number == before + 3 && got[0].times == 3 && got[0].text == "[   102][E][a.cpp:6] f(): again");
    assert(got[1].times == 1 && got[24].times == 1);
}

static void testNoMemory()
{
    noMemory = true;
    const std::string answer = get();
    noMemory = false;
    assert(answer.substr(0, 3) == "503" && has(answer, "\"code\":\"busy\""));
    assert(get().substr(0, 3) == "200");
}

// Off: nothing is kept and the RAM is back. On: the lines from then on.
static void testSwitch()
{
    fw::logging::Line line;
    assert(fw::logging::newest() && heapBlocks == 1);
    fw::logging::stop();
    __wrap_log_printf("[%6u][E][a.cpp:8] f(): nobody keeps this\r\n", 8u);
    fw::logging::endStart();
    assert(!heapBlocks && !fw::logging::newest() && !fw::logging::next(0, line) && rows(get()).empty());
    fw::logging::stop();

    fw::logging::start();
    fw::logging::start();
    assert(heapBlocks == 1 && !fw::logging::newest());
    __wrap_log_printf("[%6u][E][a.cpp:9] f(): kept again\r\n", 9u);
    assert(fw::logging::newest() == 1 && rows(get()).size() == 1);

    // Stopped between the claim of a line and its text: its writer frees the buffer.
    afterUnlock = [] {
        fw::logging::stop();
        assert(heapBlocks == 1 && !fw::logging::newest());
    };
    __wrap_log_printf("[%6u][E][a.cpp:10] f(): being written\r\n", 10u);
    assert(!afterUnlock && !heapBlocks);

    // Started again before that writer is done: the buffer stays.
    fw::logging::start();
    afterUnlock = [] {
        fw::logging::stop();
        fw::logging::start();
    };
    __wrap_log_printf("[%6u][E][a.cpp:11] f(): kept after all\r\n", 11u);
    assert(heapBlocks == 1 && fw::logging::newest() == 1);

    fw::logging::stop();
    noHeap = true;
    fw::logging::start();
    __wrap_log_printf("[%6u][E][a.cpp:12] f(): no memory\r\n", 12u);
    assert(!heapBlocks && !fw::logging::newest());
    noHeap = false;
}

int main()
{
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    fw::web::guardRequests(server);
    fw::web::registerLogApi(server);
    server.begin();
    assert(heapBlocks == 1); // Taken before main(): the core logs before setup() too.
    fw::logging::endStart(); // The sender does this on the device.
    testLogin();
    testAfter();
    testEscaping();
    testMore();
    testImportant();
    testTimes();
    testNoMemory();
    testSwitch();
}
