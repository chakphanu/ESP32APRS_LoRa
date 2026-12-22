#include "web/live.h"
#include "Arduino.h"
#include "history_storage.h"
#include "aprs/packet.h"
#include "aprs/packet_type.h"
#include "aprs/symbol.h"
#include "html_escape.h"
#include "parse_aprs.h"
#include "pbuf.h"
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

static fw::aprs::HistoryWorkspace workspace;
static TelemetryType telemetry[TLMLISTSIZE]{};
TelemetryType *Telemetry = telemetry;
static pkgListType records[PKGLISTSIZE]{};
pkgListType *pkgList = records;
fw::TaskMutex fw::aprs::historyMutex;
unsigned long millis() { return 42; }
static time_t clockValue = 1700000000;
time_t now() { return ++clockValue; }

namespace fw::position {
constexpr char kUiUnavailable[] = "--";
static bool captureUiBasePosition(double &lat, double &lon)
{
    lat = 13.5;
    lon = 100.25;
    return true;
}
}

constexpr int RF_MODE_AIS = 3;
static struct { struct { int mode = 1; } rf; } config;
static std::string sent;
bool fw::web::someoneWatches(Live kind) { assert(kind == Live::Heard); return true; }
void fw::web::showLive(Live kind, const char *text, size_t length)
{
    assert(kind == Live::Heard && strlen(text) == length);
    sent = text;
}

// The exact size, as on a board without PSRAM.
static char *allocateStringMemory(size_t size) { return static_cast<char *>(calloc(size, 1)); }

struct AsyncWebServerResponse {
    void addHeader(const char *, const char *) {}
};
struct Argument {
    int value;
    int toInt() const { return value; }
};
struct AsyncWebServerRequest {
    int index;
    std::string body;
    AsyncWebServerResponse response;
    bool hasArg(const char *) const { return true; }
    Argument arg(const char *) const { return {index}; }
    void send(AsyncWebServerResponse *) {}
    void send(int, const char *, const char *) { abort(); }
};
static AsyncWebServerResponse *beginHtmlResponse(AsyncWebServerRequest *request, char *html, size_t length)
{
    request->body.assign(html, length);
    free(html);
    return &request->response;
}

#include "pages.inc"

// The history accepts only a plain call, but keeps the packet as it came.
static int receive(const std::string &line, const char *call = "N0CALL-1", bool rf = true)
{
    rfRxInfoType info{};
    info.rssi = -120.5f;
    info.snr = -10;
    info.freqErr = -12345;
    info.rfch = 1;
    const int index = pkgListUpdate(workspace, call, line.c_str(), pkgType(strchr(line.c_str(), ':') + 1), !rf, &info);
    assert(index >= 0);
    return index;
}

static void clear()
{
    for (auto &record : records)
    {
        free(record.raw);
        record = {};
    }
    for (auto &row : telemetry)
        row = {};
}

static void heard(FILE *out)
{
    sent.clear();
    event_lastHeard(false);
    assert(!sent.empty());
    fprintf(out, "%s\n", sent.c_str());
}

static std::string detail(int index)
{
    AsyncWebServerRequest request{index, {}, {}};
    handle_aprsinfo(&request);
    const size_t start = request.body.find("<body>");
    assert(start != std::string::npos);
    return request.body.substr(start);
}

static void expectDetail(const std::string &page, const char *shown, const char *markup)
{
    if (page.find(shown) == std::string::npos || page.find(markup) != std::string::npos)
    {
        fprintf(stderr, "Expected %s without %s in\n%s\n", shown, markup, page.c_str());
        abort();
    }
}

static void helper()
{
    char out[16];
    assert(fw::web::escapeHtml("a<\t\\\r\n", 6, out, sizeof(out)) == 14 && !strcmp(out, "a&lt;&#9;&#92;"));
    // An entity is never cut and nothing follows a gap.
    assert(fw::web::escapeHtml("ab<c", 4, out, 6) == 2 && !strcmp(out, "ab"));
    assert(fw::web::escapeHtml("ab<c", 4, out, 7) == 6 && !strcmp(out, "ab&lt;"));
    out[0] = 'x';
    assert(fw::web::escapeHtml("a", 1, out, 0) == 0 && out[0] == 'x');
    assert(fw::web::escapeHtml("a\0b", 3, out, sizeof(out)) == 1);

    // Settings: a text that needs an entity for each character, and a full
    // field without a terminator.
    char name[9] = "\"><i>'&\\";
    assert(!strcmp(fw::web::escaped(name).text, "&#34;&gt;&lt;i&gt;&#39;&amp;&#92;"));
    memset(name, '"', sizeof(name));
    assert(strlen(fw::web::escaped(name).text) == sizeof(name) * 5);
    assert(!strcmp(fw::web::escaped<4>("ab<cdef").text, "ab&lt;c"));
    assert(!strcmp(fw::web::escaped('&').text, "&amp;") && !*fw::web::escaped('\0').text);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    FILE *out = fopen(argv[1], "w");
    assert(out);
    helper();

    // An object name, a callsign and paths with markup, JSON syntax and a tab.
    receive("N0CALL-1>APRS,<img src=x>,\"a\\\tb*:;<b>\"x\\'  *111111z1345.00N/10030.00E-test");
    receive("<i&\"\\>APRS,TCPIP*,qAC,<u>':!1345.00N/10030.00E-test", "N0CALL-2", false);
    heard(out);

    // The longest rows fill the table without cutting one in half.
    clear();
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        char call[11];
        snprintf(call, sizeof(call), "\"\"\"\"\"\"%03d", i);
        receive(std::string(call) + ">APRS," + std::string(180, '"') + "*:;\"\"\"\"\"\"\"\"\"*111111z1345.00N/10030.00E-",
                call + 6);
    }
    heard(out);

    // Eight digipeaters used to end the row in the middle of the path.
    clear();
    std::string path;
    for (int i = 0; i < 8; ++i)
        path += ",N0CALL-10*";
    receive("N0CALL-1>APRS" + path + ":!1345.00N/10030.00E-test");
    heard(out);

    // A receiver in AIS mode has no frequency error, but still whole rows.
    config.rf.mode = RF_MODE_AIS;
    receive("N0CALL-2>APRS:!1345.00N/10030.00E-test", "N0CALL-2");
    heard(out);
    config.rf.mode = 1;
    fclose(out);

    clear();
    const int comment = receive("N0CALL-1>APRS,<i>'*:!1345.00N/10030.00E-<script>x</script>");
    std::string page = detail(comment);
    expectDetail(page, "&lt;script&gt;x&lt;/script&gt;", "<script>");
    expectDetail(page, "&lt;i&gt;&#39;*", "<i>");
    const int message = receive("N0CALL-2>APRS::<b>A</b> :hello <b>you</b>{1", "N0CALL-2");
    page = detail(message);
    expectDetail(page, "to &lt;b&gt;A&lt;/b&gt;", "<b>");
    expectDetail(page, "hello &lt;b&gt;you", "<b>");
    receive("N0CALL-3>APRS::N0CALL-3 :PARM.<b>P,<i>", "N0CALL-3");
    receive("N0CALL-3>APRS::N0CALL-3 :UNIT.<u>,x", "N0CALL-3");
    page = detail(receive("N0CALL-3>APRS:T#001,1,2,3,4,5,00000000", "N0CALL-3"));
    expectDetail(page, "CH1 &lt;b&gt;P", "<b>");
    expectDetail(page, "1&lt;u&gt;", "<u>");
    // The destination is too long for the page, so the parser never runs. The
    // build fills variables without a value with a pattern, which would show here.
    page = detail(receive("W1AW>LONGDESTINATION:>hi", "N0CALL-5"));
    expectDetail(page, "unparsed", "Comment");
    for (const char *type : {"Position", "Object", "Message", "Telemetry"})
        expectDetail(page, "unparsed", type);
    // A quote must not end the attribute of the map link.
    page = detail(receive("N0'x'y>APRS:!1345.00N/10030.00E-", "N0CALL-4"));
    expectDetail(page, "station/N0&#39;x&#39;y/'>", "N0'x");
    clear();
}
