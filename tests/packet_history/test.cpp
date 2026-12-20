#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "AX25.h"
#include "records.h"

// One slot forces eviction when the source changes.
constexpr int PKGLISTSIZE = 1;
constexpr uint16_t FILTER_ITEM = 2, FILTER_OBJECT = 1, FILTER_STATUS = 64;
static pkgListType record{};
static pkgListType *pkgList = &record;
static bool psramBusy, lastHeard_Flag;
static unsigned lastHeardTimeout, resizeCalls;
static float rssi, snr, freqErr;
static uint8_t rfch;
static bool failResize;

static void *resize(void *old, size_t bytes)
{
    ++resizeCalls;
    return failResize ? nullptr : std::realloc(old, bytes);
}

static unsigned millis() { return 42; }
static const char *strnstr(const char *s, const char *part, size_t n)
{
    return strncmp(s, part, n) == 0 ? s : nullptr;
}
struct pbuf_t {};
struct ParseAPRS {};
static bool pkgRawToAprs(const char *, pbuf_t *, ParseAPRS &) { abort(); }
static int tlmListUpdate(pbuf_t *, const char *) { abort(); }

#define realloc resize
#include "history.inc"
#undef realloc

int main()
{
    const rfRxInfoType info{1, -90, 5, 30};
    char line[] = "W1AW>APRS:>First";
    failResize = true;
    assert(pkgListUpdate("W1AW", line, FILTER_STATUS, false, &info) == -1);
    assert(!record.raw && !record.pkg && !lastHeard_Flag);
    failResize = false;
    assert(pkgListUpdate("W1AW", line, FILTER_STATUS, false, &info) == 0);
    char *owned = record.raw;
    line[0] = 'X';
    assert(!strcmp(owned, "W1AW>APRS:>First") && record.length == sizeof(line));
    resizeCalls = 0;
    failResize = true;
    assert(pkgListUpdate("W1AW", "W1AW>APRS:>Again", FILTER_STATUS, false, &info) == 0);
    assert(resizeCalls == 0 && record.raw == owned && record.pkg == 2);
    assert(!strcmp(owned, "W1AW>APRS:>Again"));

    const rfRxInfoType other{2, -50, 2, 40};
    assert(pkgListUpdate("W1AW", "W1AW>APRS:>A longer status", FILTER_STATUS, false, &other) == -1);
    assert(pkgListUpdate("N0CALL", "N0CALL>APRS:>New source", FILTER_STATUS, true) == -1);
    assert(resizeCalls == 2 && record.raw == owned && record.length == sizeof(line));
    assert(record.pkg == 2 && !strcmp(record.calsign, "W1AW"));
    assert(!record.channel && record.rfch == 1 && record.rssi == info.rssi);
    assert(!strcmp(record.raw, "W1AW>APRS:>Again"));
    failResize = false;
    assert(pkgListUpdate("N0CALL", "N0CALL>APRS:>New source", FILTER_STATUS, true) == 0);
    assert(!strcmp(record.calsign, "N0CALL") && record.pkg == 1 && record.channel);
    assert(!strcmp(record.raw, "N0CALL>APRS:>New source"));
    std::free(record.raw);
    puts("History ownership, reuse and failed resize recovery passed");
}
