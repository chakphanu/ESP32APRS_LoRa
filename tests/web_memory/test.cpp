// GET /api/v1/memory with the real ledger, through the real web server library.
#include "api_memory.h"
#include "app/memory_ledger.h"
#include "app/power_activity.h"
#include "app/task_stacks.h"
#include "config.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <esp_heap_caps.h>
#include <new>
#include <string>

Configuration config;
static AsyncWebServer &server = *new AsyncWebServer(80);
static const std::string login = "Authorization: Basic good\r\n";
static unsigned awake = 0;
static bool noMemory = false;
static bool longNames = false;
static size_t answerBytes;
static unsigned stackSnapshots;

void fw::power::noteStandbyActivity() { ++awake; }
bool checkBasicAuthentication(const char *hash, const char *, const char *) { return !std::strcmp(hash, "good"); }
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return ""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

TaskStack taskStack(unsigned index)
{
    assert(index < taskStackCount);
    return index == 1 ? TaskStack{"APRS", 4294967295U, 0} : TaskStack{"LOOP", 1024, 8192};
}
unsigned copySystemStacks(SystemStack (&out)[systemStackRows])
{
    ++stackSnapshots;
    if (!longNames)
    {
        out[0] = {"IDLE0", 700};
        out[1] = {"wifi", 1200};
        return 2;
    }
    for (SystemStack &stack : out)
    {
        std::memset(stack.name, 1, sizeof(stack.name) - 1); // Six characters each in the answer.
        stack.name[sizeof(stack.name) - 1] = 0;
        stack.free = 65535;
    }
    return systemStackRows;
}
uint32_t systemStackSize(const char *name) { return !std::strcmp(name, "wifi") ? 0 : 4294967295U; }

// The buffer of an answer is the only large block.
void *operator new[](std::size_t size, const std::nothrow_t &) noexcept
{
    answerBytes = size;
    if (noMemory && size > 256)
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

static std::string headers;

static std::string talk(const std::string &more = login)
{
    auto *client = new AsyncClient;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::string text = "GET /api/v1/memory HTTP/1.1\r\nHost: a\r\n" + more + "\r\n";
    const unsigned before = stackSnapshots;
    client->receive(&text[0], text.size());
    for (int i = 0; i < 1000 && AsyncClient::alive; ++i)
        client->acknowledge();
    if (AsyncClient::alive)
        client->close();
    const std::string &all = AsyncClient::output;
    const size_t end = all.find("\r\n\r\n");
    headers = all.substr(0, end);
    const std::string content = all.substr(end + 4);
    if (all.substr(9, 3) == "200")
    {
        assert(stackSnapshots == before + 1);
        assert(answerBytes == content.size() + 1);
        printf("Memory JSON allocation: %zu bytes\n", answerBytes);
    }
    if (!content.empty() && content[0] == '{')
        printf("%s\n", content.c_str());
    return all.substr(9, 3) + " " + content;
}
static bool has(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

int main()
{
    using fw::memory::Kind;
    fw::web::guardRequests(server);
    fw::web::registerMemoryApi(server);
    server.begin();
    config.http_username[0] = 'u';
    config.http_password[0] = 'p';

    assert(talk("").substr(0, 3) == "401" && talk("Authorization: Basic bad\r\n").substr(0, 3) == "401" && !awake);

    noMemory = true;
    assert(talk().substr(0, 3) == "503" && has(headers, "Retry-After: 1"));
    noMemory = false;

    fw::memory::noteMemory("Settings", Kind::Fixed, 4088);
    fw::memory::noteMemory("Rain history", Kind::Heap, 11520);
    fw::memory::noteMemory("Packet history", Kind::Psram, 2400);
    fw::memory::noteMemory("Messages", Kind::Heap, 1073741823);
    mockRtcSize = 8192;
    mockRtcFree = 8000;
    std::string all = talk();
    assert(all.substr(0, 3) == "200" && has(headers, "Cache-Control: no-store") && awake == 2);
    // The sections of the linker: 0x15000 of code, 0x6500 of data and 0x10000 without a value.
    assert(has(all, "\"sram\":524288,\"code\":86016,\"data\":91392,"));
    assert(has(all, "\"heap\":4294967295,\"free\":4294967294,\"least\":4294967293,\"block\":4294967292,\"rtc_heap\":8192,\"rtc_free\":8000,"
                    "\"psram\":4294967291,\"psram_free\":4294967290,\"restart_below\":40000,"));
    // The login notes its own table.
    assert(has(all, "\"ledger\":[{\"owner\":\"Web logins\",\"kind\":\"fixed\",\"bytes\":"));
    assert(has(all, "},{\"owner\":\"Settings\",\"kind\":\"fixed\",\"bytes\":4088},{\"owner\":\"Rain history\",\"kind\":\"heap\",\"bytes\":11520},"
                    "{\"owner\":\"Packet history\",\"kind\":\"psram\",\"bytes\":2400},{\"owner\":\"Messages\",\"kind\":\"heap\",\"bytes\":1073741823}],\"refused\":0,"));
    // A stack that is not measured has no line, and an unknown size no number.
    assert(has(all, "\"stacks\":[{\"name\":\"LOOP\",\"free\":1024,\"size\":8192},{\"name\":\"LOOP\""));
    assert(!has(all, "APRS") && has(all, "{\"name\":\"IDLE0\",\"free\":700,\"size\":4294967295},{\"name\":\"wifi\",\"free\":1200}]}"));

    // The longest answer: a full ledger with long names, and every row of the stacks.
    static char names[fw::memory::ledgerRows][48];
    for (size_t i = 0; i < fw::memory::ledgerRows; ++i)
    {
        std::snprintf(names[i], sizeof(names[i]), "An owner with a name of forty bytes %02zu", i);
        fw::memory::noteMemory(names[i], Kind::Heap, 1073741823);
    }
    longNames = true;
    all = talk();
    assert(all.substr(0, 3) == "200" && has(all, "forty bytes 26") && !has(all, "forty bytes 27") && has(all, "\\u0001\\u0001"));
    assert(has(all, "\"refused\":5,") && has(all, "\"free\":65535,\"size\":4294967295}]}"));
    puts("Memory API passed");
}
