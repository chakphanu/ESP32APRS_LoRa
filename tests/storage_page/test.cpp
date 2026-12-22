#undef NDEBUG
#include "app/power_activity.h"
#include "config.h"
#include "file_table.h"
#include "html_escape.h"
#include "log_page.h"
#include "login.h"
#include "storage/log_store.h"
#include <ESPAsyncWebServer.h>
#include <cassert>
#include <memory>
#include <vector>

const char *firstName = nullptr; // Replaces the name of the first file.

struct File {
    int index = -1; // The root, or a file below it.
    std::shared_ptr<int> position = std::make_shared<int>(0);
    char text[256] = {};

    explicit operator bool() const { return index < 40; }
    bool isDirectory() const { return index < 0; }
    File openNextFile()
    {
        File next;
        next.index = (*position)++;
        std::snprintf(next.text, sizeof(next.text), "igate_%02d%04d.csv", next.index % 12 + 1,
                      2026 + next.index / 12);
        if (!next.index && firstName)
            std::snprintf(next.text, sizeof(next.text), "%s", firstName);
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
enum class FileResult { Ok, Busy, OnTrial, Failed };
bool answerRefused(AsyncWebServerRequest *, FileResult) { return false; }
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

void render(int verb, const char *argument, unsigned files = 16)
{
    AsyncWebServerRequest request;
    request.verb = verb;
    if (argument)
        request.values.emplace_back(argument, "");
    handle_storage(&request);
    assert(request.status == 200);
    // ASan checks the exact size of the page buffer.
    assert((listedFiles() >= files) && page.find("</html>") != std::string::npos);
}

bool has(const std::string &part) { return page.find(part) != std::string::npos; }

void testNames()
{
    // A name goes into a link, into the text and into two form values.
    firstName = "a\"><script>x</script>&b=1 #%?+'\x01\xe0\xb8\x81.csv";
    render(HTTP_GET, nullptr, 0);
    assert(!has("<script>x") && !has(firstName));
    assert(has("href=\"/download?FILE=a%22%3E%3Cscript%3Ex%3C%2Fscript%3E%26b%3D1%20%23%25%3F%2B%27%01%E0%B8%81.csv\" target"));
    const std::string shown = "a&#34;&gt;&lt;script&gt;x&lt;/script&gt;&amp;b=1 #%?+&#39;\xe0\xb8\x81.csv";
    assert(has("\">" + shown + "</a>"));
    for (const char *action : {"delete", "download"})
        assert(has("<input name=\"" + std::string(action) + "\" type=\"hidden\" /><input name=\"FILE\" type=\"hidden\" value=\"" + shown + "\" />"));

    // The longest name of the file system, first in a page and alone in one.
    const std::string longest(255, '"');
    firstName = longest.c_str();
    render(HTTP_GET, nullptr, 0);
    assert(listedFiles() > 5);
    firstName = nullptr;

    // Every capacity gives the whole row or nothing.
    const fw::web::FileTable table = {"", "", "/", "/download?FILE=", "", "form"};
    for (const bool directory : {false, true})
    {
        const fw::web::FileRow row = {"<\"&'%>", 5, "2026-12-22", directory};
        std::vector<char> whole(4096);
        assert(fw::web::appendFileRow(whole.data(), whole.size(), table, row));
        const size_t length = std::strlen(whole.data());
        for (size_t size = 6; size < length + 20; ++size)
        {
            std::vector<char> part(size + 1);
            std::strcpy(part.data(), "page");
            const bool fits = fw::web::appendFileRow(part.data(), size, table, row);
            assert(std::string(part.data()) == "page" + std::string(fits ? whole.data() : ""));
            assert(fits == (size > length + 4));
        }
        char full[] = "longer than the limit";
        assert(!fw::web::appendFileRow(full, 4, table, row) && !std::strcmp(full, "longer than the limit"));
    }
    char url[8];
    for (size_t size = 0; size <= sizeof(url); ++size)
        assert(fw::web::escapeUrl("a/b%", 4, url, size) == (size < 2 ? 0u : size < 5 ? 1u : size < 6 ? 4u : size < 9 ? 5u : 8u));
}

int main()
{
    render(HTTP_GET, nullptr);
    testNames();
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
