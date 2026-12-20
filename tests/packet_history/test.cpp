#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <atomic>
#include <memory>
#include <thread>
#include "app/task_mutex.h"
#include "pbuf.h"
#include "AX25.h"
#include "records.h"

constexpr int TLMLISTSIZE = 5;
static TelemetryType telemetry[TLMLISTSIZE]{};
static auto *Telemetry = telemetry;
constexpr uint16_t FILTER_ITEM = 2, FILTER_OBJECT = 1, FILTER_STATUS = 64;
static pkgListType records[PKGLISTSIZE]{};
static auto *pkgList = records;
static std::atomic<unsigned> resizeCalls{};
static float rssi, snr, freqErr;
static uint8_t rfch;
static bool failResize;

static void *allocate(size_t bytes)
{
    assert(!locked);
    ++resizeCalls;
    return failResize ? nullptr : std::malloc(bytes);
}

static uint32_t tick = 42;
static unsigned millis() { return tick; }
static time_t now() { return 100; }
// The parser seam checks ownership, not telemetry decoding.
struct ParseAPRS
{
    bool parse_aprs(pbuf_t *p)
    {
        assert(!locked);
        if (strstr(p->info_start, "PARM."))
        {
            p->flags = F_PARM;
            strcpy(p->tlm_parm.val[0], "RxTraffic");
        }
        else
        {
            p->flags = F_TLM;
            p->telemetry.val[0] = 42;
        }
        return true;
    }
};

#include "token.inc"
#include "../../src/aprs/telemetry_store.inc"
#define malloc allocate
#include "../../src/aprs/list.inc"
#undef malloc

int main()
{
    const rfRxInfoType info{1, -90, 5, 30};
    auto &record = records[0];
    StationRow top[6];
    assert(!snapshotStations(top, true));
    assert(!takeLastHeard(42));
    tick = UINT32_MAX - 500;
    requestLastHeard(1000);
    assert(!takeLastHeard(20));
    assert(takeLastHeard(499) && !takeLastHeard(500));
    tick = 42;
#if PKGLISTSIZE == 1
    char line[] = "W1AW>APRS:>First";
    failResize = true;
    assert(pkgListUpdate("W1AW", line, FILTER_STATUS, false, &info) == -1);
    assert(!record.raw && !record.pkg && !takeLastHeard(1042));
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
    assert(takeLastHeard(1042));
    std::free(record.raw);
    record = {};
#else
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        records[i].time = 100 + i;
        records[i].pkg = 100 - i;
    }
    assert(snapshotStations(top, true) == 6);
    for (int i = 0; i < 6; ++i)
        assert(top[i].pkg == unsigned(100 - i));
    assert(snapshotStations(top, false) == 6);
    for (int i = 0; i < 6; ++i)
        assert(top[i].time == 99 + PKGLISTSIZE - i);
    assert(record.time == 100 && records[29].pkg == 71);
    memset(records, 0, sizeof(records));
#endif
#if PKGLISTSIZE > 1
    // A callsign without SSID must not inherit a different station's metadata.
    assert(pkgListUpdate("W1AW-1", "W1AW-1>APRS:>First", FILTER_STATUS, false, &info) == 0);
    assert(pkgListUpdate("W1AW", "W1AW>APRS:>Second", FILTER_STATUS, false, &info) == 1);
    assert(!strcmp(records[0].calsign, "W1AW-1") && !strcmp(records[1].calsign, "W1AW"));
    assert(pkgListUpdate("W1AW", "W1AW>APRS:)HOME!1", FILTER_ITEM, false, &info) == 2);
    assert(pkgListUpdate("W1AW", "W1AW>APRS:)HOME2!2", FILTER_ITEM, false, &info) == 3);
    assert(pkgListUpdate("W1AW", "W1AW>APRS:)HOME!3", FILTER_ITEM, false, &info) == 2);
    for (auto &item : records)
    {
        std::free(item.raw);
        item = {};
    }
#endif
    const char *parm = "W1AW>APRS::W1AW     :PARM.RxTraffic";
    const char *data = "W1AW>APRS:T#001,042,000,000,000,000,00000000";
    assert(pkgListUpdate("W1AW", parm, FILTER_STATUS, false, &info) == 0);
    assert(pkgListUpdate("W1AW", data, FILTER_STATUS, false, &info) == 0);
    pkgListType copy{};
    char raw[100];
    TelemetryType tlm{};
    assert(snapshotPacket(0, copy, raw, sizeof(raw), &tlm));
    assert(copy.raw == raw && !strcmp(raw, data));
    assert(copy.tlm == 0 && !strcmp(tlm.PARM[0], "RX") && tlm.VAL[0] == 42);
    pbuf_t older{};
    older.flags = F_TLM;
    older.telemetry.val[0] = 21;
    TelemetryType view{};
    assert(displayTelemetry(view, "W1AW", older));
    assert(view.VAL[0] == 21 && !strcmp(view.PARM[1], "CH2"));
    assert(telemetry[0].VAL[0] == 42 && !telemetry[0].PARM[1][0]);
    const char *a = "W1AW>APRS:>A", *b = "W1AW>APRS:>Long frame";
    const rfRxInfoType second{2, -55, 6, 11};
    assert(pkgListUpdate("W1AW", a, FILTER_STATUS, false, &info) == 0);
    assert(!strcmp(copy.raw, data));
    auto writer = [&](const char *line, const rfRxInfoType *rf) {
        for (int i = 0; i < 10000; ++i)
            assert(pkgListUpdate("W1AW", line, FILTER_STATUS, false, rf) == 0);
    };
    std::thread first(writer, a, &info), next(writer, b, &second);
    for (int i = 0; i < 10000; ++i)
    {
        assert(snapshotPacket(0, copy, raw, sizeof(raw), nullptr));
        assert(copy.length == strlen(raw) + 1);
        assert(!strcmp(raw, copy.rfch == 1 ? a : b));
        assert(copy.rssi == (copy.rfch == 1 ? info.rssi : second.rssi));
    }
    first.join();
    next.join();
    assert(record.pkg == 20003);
    std::free(record.raw);
    puts("History ownership, reuse and failed resize recovery passed");
}
