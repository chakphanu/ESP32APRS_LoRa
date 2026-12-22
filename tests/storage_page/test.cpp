#undef NDEBUG
#include "app/power_activity.h"
#include "config.h"
#include "log_page.h"
#include "login.h"
#include "storage/log_store.h"
#include <ESPAsyncWebServer.h>
#include <cassert>
#include <memory>

struct File {
    int index = -1; // The root, or a file below it.
    std::shared_ptr<int> position = std::make_shared<int>(0);
    char text[32] = {};

    explicit operator bool() const { return index < 40; }
    bool isDirectory() const { return index < 0; }
    File openNextFile()
    {
        File next;
        next.index = (*position)++;
        std::snprintf(next.text, sizeof(next.text), "igate_%02d%04d.csv", next.index % 12 + 1,
                      2026 + next.index / 12);
        return next;
    }
    const char *name() const { return text; }
    int size() const { return 123456; }
    time_t getLastWrite() const { return 1798000000; }
};

struct {
    unsigned long totalBytes() { return 3538944; }
    unsigned long usedBytes() { return 1234567; }
    File open(const char *) { return {}; }
} LITTLEFS;

Configuration config{};
void fw::power::noteStandbyActivity() {}
namespace fw::web {
enum class FileResult { Ok, Busy, Failed };
FileResult removeStorageFile(const String &) { return FileResult::Ok; }
}

std::string page;
char *allocateStringMemory(size_t size) { return static_cast<char *>(std::calloc(size, 1)); }
AsyncWebServerResponse *beginHtmlResponse(AsyncWebServerRequest *request, char *html, size_t length)
{
    page.assign(html, length);
    std::free(html);
    return &request->response;
}

#include "storage.inc"

unsigned listedFiles()
{
    unsigned count = 0;
    for (size_t at = 0; (at = page.find("/download?FILE=", at)) != std::string::npos; ++at)
        ++count;
    return count;
}

void render(int verb, const char *argument)
{
    AsyncWebServerRequest request;
    request.verb = verb;
    if (argument)
        request.values.emplace_back(argument, "");
    handle_storage(&request);
    assert(request.status == 200);
    // ASan checks the exact size of the page buffer.
    assert(listedFiles() == 16 && page.find("</html>") != std::string::npos);
}

int main()
{
    render(HTTP_GET, nullptr);
#ifdef LOG_FILE
    using namespace fw::storage;
    assert(page.find("RAM LOG") != std::string::npos);
    const char row[] = "2026-12-22 10:00:00,1\r\n";
    for (size_t kind = 0; kind < logKindCount; ++kind)
        for (int i = 0; i < 300; ++i)
            assert(logStore().push(LogKind(kind), "h\r\n", 3, row, sizeof(row) - 1, 0) ==
                   LogStore::Result::Stored);
    render(HTTP_GET, nullptr);
    render(HTTP_GET, "ramclear");
    assert(logStore().stats().rows[0] == 300);
    render(HTTP_POST, "ramclear");
    assert(logStore().stats().rows[0] == 0);
#endif
    std::puts("storage page passed");
}
