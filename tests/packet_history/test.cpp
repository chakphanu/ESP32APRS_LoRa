#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include "history_storage.h"
#include "aprs/packet_type.h"
#include "parse_aprs.h"
#include "TimeLib.h"
#include "pbuf.h"
#include "AX25.h"

using fw::aprs::TelemetryKind;

// Each test thread is one producer.
static thread_local fw::aprs::HistoryWorkspace workspace;
static TelemetryType telemetry[TLMLISTSIZE]{};
TelemetryType *Telemetry = telemetry;
static pkgListType records[PKGLISTSIZE]{};
pkgListType *pkgList = records;
static fw::aprs::HeardSignal signals[SIGNALLISTSIZE]{};
static std::atomic<unsigned> resizeCalls{};
static bool failResize;
static unsigned failAtCall;

extern "C" void *__real_malloc(size_t bytes);
extern "C" void *__wrap_malloc(size_t bytes)
{
    assert(!locked);
    const unsigned call = ++resizeCalls;
    return failResize || (failAtCall && failAtCall == call) ? nullptr : __real_malloc(bytes);
}

static uint32_t tick = 42;
unsigned long millis() { return tick; }
static std::atomic<time_t> clockValue{100};
time_t now() { return clockValue.load(); }

static void resetTables()
{
    for (auto &record : records)
    {
        std::free(record.raw);
        record = {};
    }
    for (auto &row : telemetry)
        row = {};
    clockValue = 100;
}

static int receive(const char *line, bool channel = true)
{
    char call[11]{};
    const char *end = strchr(line, '>');
    assert(end && end - line < (int)sizeof(call));
    memcpy(call, line, end - line);
    const rfRxInfoType info{1, -90, 5, 30};
    return pkgListUpdate(workspace, call, line, pkgType(strchr(line, ':') + 1), channel, &info);
}

static TelemetryType snapshot(int idx, const char *expectedRaw)
{
    pkgListType record{};
    TelemetryType row{};
    char raw[300];
    assert(snapshotPacket(idx, record, raw, sizeof(raw), &row));
    assert(!strcmp(raw, expectedRaw));
    assert(record.tlm >= 0);
    return row;
}

static void testTelemetryOwners()
{
    resetTables();
    receive("W1AW>APRS::W1AW-1   :PARM.RxTraffic,Speed", false);
    receive("W1AW>APRS::W1AW-1   :UNIT.V,A", false);
    receive("W1AW>APRS::W1AW-1   :EQNS.0,2,0");
    receive("W1AW>APRS::W1AW-1   :BITS.10000000,Title");
    const char *one = "W1AW-1>APRS:T#001,042,005,000,000,000,01000000";
    auto first = snapshot(receive(one, false), one);
    assert(!strcmp(first.PARM[0], "RX") && !strcmp(first.PARM[1], "Speed"));
    assert(!strcmp(first.UNIT[0], "V") && first.EQNS_FLAG && first.EQNS[1] == 2);
    assert(first.seq == 1 && first.VAL[0] == 42 && first.VAL[1] == 5);
    assert(first.BITS_FLAG == 128 && first.BITS == 64 && first.ch_mask == 31);

    receive("W1AW>APRS:}K1ABC-1>APRS::K1ABC-1  :PARM.RxTraffic,Speed");
    receive("W1AW>APRS:}K1ABC-2>APRS::K1ABC-2  :PARM.Volt,Temp");
    receive("W1AW>APRS:}K1ABC-1>APRS::K1ABC-1  :UNIT.V,A");
    receive("W1AW>APRS:}K1ABC-2>APRS::K1ABC-2  :UNIT.A,C");
    receive("W1AW>APRS:}K1ABC-1>APRS::K1ABC-1  :EQNS.0,2,0");
    receive("W1AW>APRS:}K1ABC-2>APRS::K1ABC-2  :EQNS.0,3,0");
    receive("W1AW>APRS:}K1ABC-1>APRS::K1ABC-1  :BITS.10000000,Title");
    receive("W1AW>APRS:}K1ABC-2>APRS::K1ABC-2  :BITS.01000000,Title");
    const char *direct1 = "K1ABC-1>APRS:T#011,042,000,000,000,000,01000000";
    const char *direct2 = "K1ABC-2>APRS:T#022,081,000,000,000,000,10000000";
    auto direct = snapshot(receive(direct1, false), direct1);
    assert(!strcmp(direct.owner.callsign, "K1ABC-1") && !strcmp(direct.PARM[0], "RX"));
    assert(direct.seq == 11 && direct.VAL[0] == 42 && direct.BITS_FLAG == 128);
    direct = snapshot(receive(direct2, false), direct2);
    assert(!strcmp(direct.owner.callsign, "K1ABC-2") && !strcmp(direct.PARM[0], "Volt"));
    assert(direct.seq == 22 && direct.VAL[0] == 81 && direct.BITS_FLAG == 64);
    const char *wrapped1 = "W1AW>APRS:}K1ABC-1>APRS:T#012,043,000,000,000,000,11000000";
    const char *wrapped2 = "W1AW>APRS:}K1ABC-2>APRS:T#023,082,000,000,000,000,10000000";
    const int gateway = receive(wrapped1);
    auto inner1 = snapshot(gateway, wrapped1);
    assert(receive(wrapped2) == gateway);
    auto inner2 = snapshot(gateway, wrapped2);
    assert(!strcmp(inner1.PARM[0], "RX") && !strcmp(inner1.UNIT[0], "V"));
    assert(inner1.EQNS_FLAG && inner1.EQNS[1] == 2 && inner1.BITS_FLAG == 128);
    assert(!strcmp(inner1.owner.callsign, "K1ABC-1"));
    assert(inner1.seq == 12 && inner1.VAL[0] == 43 && inner1.BITS == 192);
    assert(!strcmp(inner2.PARM[0], "Volt") && !strcmp(inner2.UNIT[0], "A"));
    assert(inner2.EQNS_FLAG && inner2.EQNS[1] == 3 && inner2.BITS_FLAG == 64);
    assert(!strcmp(inner2.owner.callsign, "K1ABC-2"));
    assert(inner2.seq == 23 && inner2.VAL[0] == 82 && inner2.BITS == 128);
    const int idx = receive(wrapped1);
    assert(idx == gateway);
    const auto restored = snapshot(idx, wrapped1);
    assert(!strcmp(restored.owner.callsign, "K1ABC-1") && restored.seq == 12);
    assert(!strcmp(restored.PARM[0], "RX") && restored.EQNS[1] == 2);
    assert(records[idx].channel && !strcmp(records[idx].calsign, "W1AW"));
    assert(!strcmp(records[idx].raw, wrapped1));
    resetTables();
}

static void testDefinitionHints()
{
    resetTables();
    const char *valueA = "K1ABC-1>APRS:T#001,042,000,000,000,000,00000000";
    const char *valueB = "K1ABC-2>APRS:T#002,081,000,000,000,000,00000000";
    const char *parmA = "W1AW>APRS::K1ABC-1  :PARM.RxTraffic";
    const char *parmB = "W1AW>APRS::K1ABC-2  :PARM.TxTraffic";
    receive(valueA);
    receive(valueB);

    clockValue = 110;
    const int idx = receive(parmA);
    auto row = snapshot(idx, parmA);
    assert(records[idx].tlm == 0 && row.seq == 1 && row.time == 110);
    assert(!strcmp(row.PARM[0], "RX"));

    // RF updates telemetry in a row of its own.
    clockValue = 120;
    const int heard = receive(parmB, false);
    assert(records[heard].rf.rfch == 1);
#if PKGLISTSIZE > 1
    assert(heard != idx);
    row = snapshot(idx, parmA);
    assert(row.seq == 1 && row.VAL[0] == 42 && row.time == 110);
    assert(!strcmp(row.owner.callsign, "K1ABC-1") && !strcmp(row.PARM[0], "RX"));
#endif
    row = snapshot(receive(valueB), valueB);
    assert(row.seq == 2 && row.VAL[0] == 81 && !strcmp(row.PARM[0], "TX"));

    // Switch the owner of a single definition history row in both directions.
    const int definition = receive(parmA);
    assert(receive(parmB) == definition);
    row = snapshot(definition, parmB);
    assert(!strcmp(row.owner.callsign, "K1ABC-2") && row.seq == 2);
    assert(receive(parmA) == definition);
    row = snapshot(definition, parmA);
    assert(!strcmp(row.owner.callsign, "K1ABC-1") && row.seq == 1);
    assert(!strcmp(row.PARM[0], "RX"));
    resetTables();
}

static void parseFrame(const char *line, pbuf_t &frame, bool includeNul = false)
{
    frame = {};
    assert(strlen(line) < sizeof(frame.data));
    strcpy(frame.data, line);
    frame.packet_len = strlen(line) + includeNul;
    frame.buf_len = sizeof(frame.data);
    frame.srccall_end = strchr(frame.data, '>');
    const char *colon = strchr(frame.data, ':');
    const char *comma = strchr(frame.srccall_end, ',');
    frame.dstcall_end = comma && comma < colon ? comma : colon;
    const char *dash = strchr(frame.srccall_end, '-');
    frame.dstcall_end_or_ssid = dash && dash < frame.dstcall_end ? dash : frame.dstcall_end;
    frame.info_start = colon + 1;
    ParseAPRS parser;
    assert(parser.parse_aprs(&frame));
}

static bool checkDefinitionOwner(const char *frame, const char *owner, const char *value, unsigned seq)
{
    resetTables();
    const char *other = "W1AW>APRS:T#001,042,000,000,000,000,00000000";
    receive(other);
    receive("K1ABC>APRS:T#002,043,000,000,000,000,00000000");
    receive(value);
    clockValue = 200;
    const int idx = receive(frame);
    auto web = snapshot(idx, frame);
    assert(web.time == 200 && !strcmp(records[idx].calsign, "W1AW"));
    assert(!strcmp(web.owner.callsign, owner) && web.seq == seq);
    assert(!strcmp(web.PARM[0], "RX"));

    pbuf_t parsed{};
    parseFrame(frame, parsed);
    assert(parsed.flags & F_PARM);
    TelemetryType popup{};
    assert(overlayTelemetry(web, frame, strlen(frame), parsed));
    const auto payload = fw::aprs::tnc2Payload(frame, strlen(frame));
    pbuf_t popupFrame{};
    parseFrame(payload.source, popupFrame);
    assert(!displayTelemetry(popup, payload.source, strlen(payload.source), popupFrame));
    const bool correctWeb = !strcmp(web.owner.callsign, owner) && web.seq == seq &&
        web.VAL[0] == 81 && !strcmp(web.PARM[0], "RX");
    const bool correctPopup = !strcmp(popup.owner.callsign, owner) && popup.seq == seq &&
        popup.VAL[0] == 81 && !strcmp(popup.PARM[0], "RX");
    if (!correctWeb || !correctPopup)
        fprintf(stderr, "Definition %s: web owner=%s seq=%u popup owner=%s seq=%u\n",
                owner, web.owner.callsign, unsigned(web.seq), popup.owner.callsign, unsigned(popup.seq));
    bool outerUnchanged = false;
    bool innerUnchanged = false;
    for (const auto &row : telemetry)
    {
        if (!strcmp(row.owner.callsign, "W1AW"))
            outerUnchanged = row.seq == 1 && row.VAL[0] == 42 && !row.PARM[0][0];
        if (!strcmp(row.owner.callsign, "K1ABC"))
            innerUnchanged = row.seq == 2 && row.VAL[0] == 43 && !row.PARM[0][0];
    }
    return correctWeb && correctPopup && outerUnchanged && innerUnchanged;
}

static void testMutatedDefinitionOwner()
{
    const bool direct = checkDefinitionOwner(
        "W1AW>APRS::K1PHG-1  :PARM.RxTraffic,Speed", "K1PHG-1",
        "K1PHG-1>APRS:T#003,081,000,000,000,000,00000000", 3);
    const bool wrapped = checkDefinitionOwner(
        "W1AW>APRS:}K1ABC>APRS::K1RNG-1  :PARM.RxTraffic,Speed", "K1RNG-1",
        "K1RNG-1>APRS:T#004,081,000,000,000,000,00000000", 4);
    assert(direct && wrapped);
    resetTables();

    // Names that contain comment markers must survive decoding and rendering.
    const char *object = "W1AW>APRS:;PHG HOME *211200z4903.50N/07201.75W>PHG1234|ss1122334455|";
    const char *newerObject = "W1AW>APRS:;PHG HOME *211200z4903.50N/07201.75W>PHG1234|!#$$|";
    const char *item = "W1AW>APRS:}K1ABC>APRS:)RNG-HOME!4903.50N/07201.75W>RNG1234|ss1122334455|";
    receive(object);
    auto latest = snapshot(receive(newerObject), newerObject);
    assert(latest.seq == 2 && latest.VAL[0] == 276);
    pbuf_t parsed{};
    parseFrame(object, parsed);
    assert(overlayTelemetry(latest, object, strlen(object), parsed));
    assert(latest.owner.kind == TelemetryKind::Object && !strcmp(latest.owner.name, "PHG HOME"));
    assert(!strcmp(latest.owner.callsign, "W1AW") && latest.seq == 7544 && latest.VAL[0] == 1472);
    auto itemView = snapshot(receive(item), item);
    parseFrame(item, parsed);
    assert(overlayTelemetry(itemView, item, strlen(item), parsed));
    assert(itemView.owner.kind == TelemetryKind::Item && !strcmp(itemView.owner.name, "RNG-HOME"));
    assert(!strcmp(itemView.owner.callsign, "K1ABC") && itemView.seq == 7544 && itemView.VAL[0] == 1472);
    resetTables();
}

static void testRFAndOverlay()
{
    resetTables();
    const char *wrappedParm = "W1AW>APRS:}K1ABC-1>APRS::K1ABC-1  :PARM.RxTraffic";
    assert(receive(wrappedParm, false) == -1);
    for (const auto &record : records)
        assert(!record.raw);
    const char *old = "K1ABC-1>APRS:T#001,042,000,000,000,000,01000000";
    const char *newer = "K1ABC-1>APRS:T#002,081,000,000,000,000,10000000";
    const int idx = receive(old);
    auto first = snapshot(idx, old);
    assert(!strcmp(first.PARM[0], "RX"));
    assert(receive(newer) == idx);
    auto latest = snapshot(idx, newer);
    assert(latest.seq == 2 && latest.VAL[0] == 81);
    assert(records[idx].channel && records[idx].rf.rfch == 0);
    pbuf_t older{};
    parseFrame(old, older);
    TelemetryType popup{};
    assert(displayTelemetry(popup, old, strlen(old), older));
    assert(popup.seq == 1 && popup.VAL[0] == 42 && popup.BITS == 64);
    assert(!strcmp(popup.PARM[0], "RX"));
    assert(overlayTelemetry(latest, old, strlen(old), older));
    assert(latest.seq == 1 && latest.VAL[0] == 42 && latest.BITS == 64);
    assert(snapshot(idx, newer).seq == 2 && first.seq == 1);

    const char *wrappedValue = "W1AW>APRS:}K1ABC-1>APRS:T#003,099,000,000,000,000,10000000";
    assert(receive(wrappedValue, false) == -1);
    latest = snapshot(idx, newer);
    assert(latest.seq == 3 && latest.VAL[0] == 99);
    pbuf_t wrapped{};
    parseFrame(wrappedValue, wrapped);
    assert(displayTelemetry(popup, wrappedValue, strlen(wrappedValue), wrapped));
    assert(popup.seq == 3 && !strcmp(popup.PARM[0], "RX"));

    // A failed resize leaves the original history row and cache intact.
    resizeCalls = 0;
    failAtCall = 1;
    assert(receive("K1ABC-1>APRS:T#004,123,000,000,000,000,00000000,longer than its row") == -1);
    failAtCall = 0;
    assert(snapshot(idx, newer).seq == 3);
    // A failed parser allocation must not associate the row with some old slot.
    workspace.frame.reset();
    resizeCalls = 0;
    failAtCall = 1;
    assert(receive(newer) == idx);
    failAtCall = 0;
    pkgListType record{};
    char raw[300];
    TelemetryType view = latest;
    assert(snapshotPacket(idx, record, raw, sizeof(raw), &view));
    assert(!strcmp(raw, newer) && record.tlm == -1 && !view.owner.callsign[0]);
    assert(receive(newer) == idx);
    assert(snapshot(idx, newer).seq == 2);
    resetTables();
}

#if PKGLISTSIZE > 1
// A row per radio: APRS-IS must not take over or hide what a radio has heard.
static void testRowsPerRadio()
{
    resetTables();
    const rfRxInfoType first{1, -90, 5, 30, 3809, 8, true}, second{2, -55, 6, 11}, tnc{};
    const auto update = [](const char *line, bool channel, const rfRxInfoType *rf) {
        const std::string call(line, strchr(line, '>') - line);
        return pkgListUpdate(workspace, call.c_str(), line, FILTER_STATUS, channel, rf);
    };
    const char *net = "W1AW>APRS,TCPIP*:>From the Internet";
    const char *air = "W1AW>APRS:>Heard on RF1";
    const int internet = update(net, true, nullptr);
    const int rf1 = update(air, false, &first);
    assert(internet >= 0 && rf1 >= 0 && rf1 != internet);
    assert(records[internet].channel && !records[internet].rf.rfch && records[internet].rf.rssi == -140);
    assert(!strcmp(records[internet].raw, net) && records[internet].pkg == 1);
    assert(!records[rf1].channel && records[rf1].rf.rfch == 1 && records[rf1].rf.rssi == -90);
    assert(records[rf1].rf.lora && records[rf1].rf.airtimeMs == 3809 && records[rf1].rf.codingRate == 8);
    assert(!records[internet].rf.airtimeMs && !records[internet].rf.codingRate);
    const int rf2 = update("W1AW>APRS:>Heard on RF2", false, &second);
    assert(rf2 != rf1 && rf2 != internet && records[rf2].rf.rfch == 2 && records[rf2].rf.rssi == -55);
    // A radio that does not tell the coding rate gives no airtime.
    assert(!records[rf2].rf.airtimeMs && !records[rf2].rf.codingRate);

    // The Internet copy of a packet leaves the RF values alone.
    records[rf1].time = 50;
    assert(update(net, true, nullptr) == internet && records[internet].pkg == 2);
    assert(records[rf1].rf.rssi == -90 && records[rf1].rf.snr == 5 && records[rf1].rf.freqErr == 30);
    assert(records[rf1].time == 50 && records[rf1].pkg == 1 && !strcmp(records[rf1].raw, air));

    // KISS has no radio and shares the row of the Internet.
    const char *kiss = "W1AW>APRS:>From a KISS client";
    assert(update(kiss, false, &tnc) == internet);
    assert(!records[internet].channel && !records[internet].rf.rfch && records[internet].pkg == 3);
    assert(!strcmp(records[internet].raw, kiss));
    assert(!records[internet].rf.lora && records[internet].rf.rssi == 0);
    const rfRxInfoType unassigned{0, -60, 1, 2, 0, 0, true};
    assert(update(kiss, false, &unassigned) == internet);
    assert(!records[internet].rf.lora && records[internet].rf.rssi == -60);
    assert(update(net, true, &first) == internet);
    const auto &absent = records[internet].rf;
    assert(!absent.rfch && !absent.lora && absent.rssi == -140 && !absent.snr && !absent.freqErr);
    assert(!absent.airtimeMs && !absent.codingRate);

    // A full table of RF rows loses at most one of them to the Internet.
    resetTables();
    const auto station = [&](int number, bool channel) {
        char line[32];
        snprintf(line, sizeof(line), "K%dAB>APRS:>x", number);
        return update(line, channel, channel ? nullptr : &first);
    };
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        assert(station(i, false) == i);
        records[i].time = 100 + i;
    }
    assert(station(100, true) == 0); // The oldest row, once.
    const auto &replaced = records[0].rf;
    assert(!replaced.rfch && !replaced.lora && replaced.rssi == -140);
    assert(!replaced.snr && !replaced.freqErr && !replaced.airtimeMs && !replaced.codingRate);
    for (int i = 101; i < 101 + 3 * PKGLISTSIZE; ++i)
        assert(station(i, true) == 0);
    for (int i = 1; i < PKGLISTSIZE; ++i)
        assert(records[i].rf.rfch == 1 && records[i].time == 100 + i);

    // A free row comes first, then the oldest Internet row, before any older RF row.
    resetTables();
    assert(station(1, false) == 0 && station(2, true) == 1);
    records[0].time = 100;
    records[1].time = 200;
    for (int i = 2; i < PKGLISTSIZE; ++i)
    {
        assert(station(10 + i, false) == i);
        records[i].time = 300 + i;
        if (i + 1 < PKGLISTSIZE)
            assert(!records[i + 1].raw);
    }
    assert(station(200, true) == 1 && !records[1].rf.rfch);
    assert(records[0].rf.rfch == 1 && !strcmp(records[0].calsign, "K1AB"));
    // A packet from a radio takes the oldest row, as before.
    records[1].time = 200;
    assert(station(201, false) == 0 && records[0].rf.rfch == 1);
    resetTables();
    // A free row before an Internet row that could be reused.
    assert(station(1, true) == 0);
    records[0].time = 1;
    assert(station(2, true) == 1);
    resetTables();
}
#endif

// What the radios hear goes into the table of signals, with the clock of a row.
static void testSignals()
{
    resetTables();
    heardSignals = signals;
    const rfRxInfoType first{1, -90, 5, 30, 400, 5}, second{2, -55, 6, 11};
    fw::aprs::HeardSignal copy{};
    assert(!snapshotSignal("W1AW", 1, copy));
    const char *direct = "W1AW>APRS:>Direct";
    const int idx = pkgListUpdate(workspace, "W1AW", direct, FILTER_STATUS, false, &first);
    assert(pkgListUpdate(workspace, "W1AW", "W1AW>APRS,HS5TQA*:>Relayed", FILTER_STATUS, false, &first) == idx);
    assert(snapshotSignal("W1AW", 1, copy));
    assert(copy.direct == 1 && copy.digipeated == 1 && copy.airtimeMs == 800);
    assert(!snapshotSignal("W1AW", 2, copy));
    pkgListUpdate(workspace, "W1AW", direct, FILTER_STATUS, false, &second);
    assert(snapshotSignal("W1AW", 2, copy) && copy.direct == 1 && !copy.airtimeMs);
    // Nothing from the Internet, a TNC or KISS.
    const rfRxInfoType tnc{};
    pkgListUpdate(workspace, "N0NET", "N0NET>APRS:>x", FILTER_STATUS, true);
    pkgListUpdate(workspace, "N0TNC", "N0TNC>APRS:>x", FILTER_STATUS, true, &first);
    pkgListUpdate(workspace, "N0KISS", "N0KISS>APRS:>x", FILTER_STATUS, false, &tnc);
    for (const char *call : {"N0NET", "N0TNC", "N0KISS"})
        for (const uint8_t radio : {0, 1, 2})
            assert(!snapshotSignal(call, radio, copy));
    // A third-party packet makes no row, but the gateway was heard.
    assert(pkgListUpdate(workspace, "N0GW", "N0GW>APRS:}K1ABC>APRS:>x", FILTER_THIRDPARTY, false, &first) == -1);
    assert(snapshotSignal("N0GW", 1, copy) && copy.direct == 1);
    assert(!snapshotSignal("K1ABC", 1, copy));
    heardSignals = nullptr;
    assert(!snapshotSignal("W1AW", 1, copy));
    assert(pkgListUpdate(workspace, "W1AW", direct, FILTER_STATUS, false, &first) >= 0);
    resetTables();
}

static void testEviction()
{
    resetTables();
    const char *one = "W1AW-1>APRS:T#001,042,000,000,000,000,00000000";
    const char *two = "W1AW-2>APRS:T#002,081,000,000,000,000,00000000";
    clockValue = 0;
    const int idxA = receive(one);
    const int idxB = receive(two);
    assert(snapshot(idxB, two).seq == 2);
#if PKGLISTSIZE > 1
    assert(snapshot(idxA, one).seq == 1);
#else
    (void)idxA;
#endif
    assert(!strcmp(telemetry[0].owner.callsign, "W1AW-1"));
    assert(!strcmp(telemetry[1].owner.callsign, "W1AW-2"));

#if PKGLISTSIZE > 1
    // Two history rows can reference the same telemetry slot.
    const char *definition = "W1AW>APRS::W1AW-1   :PARM.RxTraffic";
    const int idxDefinition = receive(definition);
    assert(snapshot(idxDefinition, definition).seq == 1);
    assert(records[idxA].tlm == records[idxDefinition].tlm);
#endif
    // Fill the telemetry cache without consuming history slots.
    for (int i = 0; i < TLMLISTSIZE; ++i)
    {
        ++clockValue;
        char frame[100];
        snprintf(frame, sizeof(frame), "GATE>APRS:}K1AB%d>APRS:T#014,099,000,000,000,000,00000000", i);
        assert(receive(frame, false) == -1);
    }
    pkgListType record{};
    char raw[300];
    TelemetryType row{};
    assert(snapshotPacket(idxB, record, raw, sizeof(raw), &row));
    assert(!strcmp(raw, two) && record.tlm == -1 && !row.owner.callsign[0]);
#if PKGLISTSIZE > 1
    assert(snapshotPacket(idxA, record, raw, sizeof(raw), &row));
    assert(!strcmp(raw, one) && record.tlm == -1 && !row.owner.callsign[0]);
    assert(snapshotPacket(idxDefinition, record, raw, sizeof(raw), &row));
    assert(!strcmp(raw, definition) && record.tlm == -1 && !row.owner.callsign[0]);
#endif
    ++clockValue;
    receive("W1AW>APRS::W1AW-1   :PARM.RxTraffic");
#if PKGLISTSIZE > 1
    assert(snapshotPacket(idxA, record, raw, sizeof(raw), &row));
    assert(!strcmp(raw, one) && record.tlm == -1 && !row.owner.callsign[0]);
    assert(receive(one) == idxA);
    row = snapshot(idxA, one);
#else
    row = snapshot(receive(one), one);
#endif
    assert(!strcmp(row.owner.callsign, "W1AW-1") && !strcmp(row.PARM[0], "RX"));
    assert(row.seq == 1 && row.VAL[0] == 42);
    resetTables();
}

static void testFullTelemetryCache()
{
    resetTables();
    for (int i = 0; i < TLMLISTSIZE - 1; ++i)
    {
        ++clockValue;
        char frame[100];
        snprintf(frame, sizeof(frame), "GATE>APRS:}K1AB%d>APRS:T#014,099,000,000,000,000,00000000", i);
        assert(receive(frame, false) == -1);
    }
    const char *last = "W1AW>APRS:T#001,042,000,000,000,000,00000000";
    const char *updated = "W1AW>APRS:T#002,081,000,000,000,000,00000000";
    const int idx = receive(last);
    assert(snapshot(idx, last).seq == 1 && records[idx].tlm == TLMLISTSIZE - 1);

    // A matching owner may be updated after the clock moves backwards.
    clockValue = 5;
    assert(receive(updated) == idx);
    auto row = snapshot(idx, updated);
    assert(row.seq == 2 && row.VAL[0] == 81 && row.time == 5);
    assert(records[idx].tlm == TLMLISTSIZE - 1);

    pbuf_t oldFrame{};
    parseFrame(last, oldFrame);
    TelemetryType popup{};
    assert(displayTelemetry(popup, last, strlen(last), oldFrame));
    assert(popup.time == 5 && popup.seq == 1 && popup.VAL[0] == 42);
    assert(snapshot(idx, updated).seq == 2);

    // A new owner resets future timestamps when selecting the oldest slot.
    clockValue = 10;
    const char *replacement = "K2XYZ>APRS:T#003,099,000,000,000,000,00000000";
    const int replaced = receive(replacement);
    assert(snapshot(replaced, replacement).seq == 3 && records[replaced].tlm == 0);
    assert(telemetry[1].time == 0 && telemetry[TLMLISTSIZE - 1].time == 5);
    row = snapshot(receive(updated), updated);
    assert(!strcmp(row.owner.callsign, "W1AW") && row.seq == 2 && row.time == 10);
    resetTables();
}

static void testBase91Owners()
{
    resetTables();
    const char *item1 = "W1AW-1>APRS:)HO-M E!4903.50N/07201.75W>|!!\"\"|";
    const char *item2 = "W1AW-2>APRS:)HO-M E!4903.50N/07201.75W>|!#$$|";
    const char *object = "W1AW-1>APRS:;HO-M E   *211200z4903.50N/07201.75W>|!%&&|";
    const char *sameName = "W1AW-1>APRS:)ho-M E!4903.50N/07201.75W>|ss1122334455|";
    const char *station = "W1AW-1>APRS:!4903.50N/07201.75W>|ss1122334455|";
    const int idxA = receive(item1);
    const int idxB = receive(item2);
    const int idxC = receive(object);
    auto row = snapshot(idxC, object);
    assert(row.owner.kind == TelemetryKind::Object && !strcmp(row.owner.name, "HO-M E"));
    assert(row.VAL[0] == 460 && row.seq == 4);
#if PKGLISTSIZE > 1
    row = snapshot(idxA, item1);
    assert(row.owner.kind == TelemetryKind::Item && !strcmp(row.owner.name, "HO-M E"));
    assert(!strcmp(row.owner.callsign, "W1AW-1") && row.VAL[0] == 92 && row.seq == 0);
    row = snapshot(idxB, item2);
    assert(!strcmp(row.owner.callsign, "W1AW-2") && row.VAL[0] == 276 && row.seq == 2);
#else
    (void)idxA;
    (void)idxB;
#endif
    row = snapshot(receive(sameName), sameName);
    assert(row.owner.kind == TelemetryKind::Item && !strcmp(row.owner.name, "ho-M E"));
    assert(row.seq == 7544 && row.VAL[0] == 1472 && row.VAL[4] == 1840);
    row = snapshot(receive(station), station);
    assert(row.owner.kind == TelemetryKind::Station && !row.owner.name[0]);
    assert(row.seq == 7544 && row.ch_mask == 31);
    const char *wrappedItem = "W1AW>APRS:}W1AW-2>APRS:)HO-M E!4903.50N/07201.75W>|ss1122334455|";
    row = snapshot(receive(wrappedItem), wrappedItem);
    assert(row.owner.kind == TelemetryKind::Item && !strcmp(row.owner.name, "HO-M E"));
    assert(!strcmp(row.owner.callsign, "W1AW-2") && row.seq == 7544 && row.VAL[0] == 1472);

    // An ambiguous name-only definition is not an object/item definition.
    receive("W1AW-1>APRS::HO-M E   :PARM.Wrong");
    row = snapshot(receive(object), object);
    assert(!row.PARM[0][0]);
    const char *otherObject = "W1AW-1>APRS:;OTHER    *211200z4903.50N/07201.75W>|!#$$|";
    auto other = snapshot(receive(otherObject), otherObject);
    assert(other.owner.kind == TelemetryKind::Object && !strcmp(other.owner.name, "OTHER"));
    assert(!strcmp(other.owner.callsign, "W1AW-1") && other.seq == 2 && other.VAL[0] == 276);
    pbuf_t frame{};
    // Owner changes in snapshots clear metadata, including the cache timestamp.
    parseFrame(object, frame);
    assert(overlayTelemetry(other, object, strlen(object), frame));
    assert(other.time == 0 && !strcmp(other.owner.name, "HO-M E") && other.seq == 4);
    parseFrame(item1, frame);
    assert(overlayTelemetry(row, item1, strlen(item1), frame));
    assert(row.time == 0 && row.owner.kind == TelemetryKind::Item && row.seq == 0);
    parseFrame(sameName, frame);
    assert(overlayTelemetry(row, sameName, strlen(sameName), frame) && !row.PARM[0][0]);
    assert(row.owner.kind == TelemetryKind::Item && !strcmp(row.owner.name, "ho-M E"));
    assert(row.seq == 7544 && row.VAL[0] == 1472);
    resetTables();
}

static void checkDigitalRender(const TelemetryType &sample, const char *digits)
{
    assert(sample.bits_valid == (digits != nullptr));
    for (int i = 0; digits && i < 8; ++i)
        assert(fw::aprs::telemetryBit(sample.BITS, i) == (digits[i] == '1'));
}

static void testDigitalTelemetry()
{
    resetTables();
    receive("K1ABC-1>APRS::K1ABC-1  :PARM.Temp,Volt");
    receive("K1ABC-1>APRS::K1ABC-1  :UNIT.C,V");
    receive("K1ABC-1>APRS::K1ABC-1  :EQNS.0,2,1");

    for (unsigned channel = 0; channel < 8; ++channel)
    {
        char digits[] = "00000000";
        digits[channel] = '1';
        const unsigned expected = 0x80u >> channel;
        const unsigned base91Value = 1u << channel;
        char definition[96], sample[96], base91[96];
        snprintf(definition, sizeof(definition), "K1ABC-1>APRS::K1ABC-1  :BITS.%s,Status", digits);
        snprintf(sample, sizeof(sample), "K1ABC-1>APRS:T#001,001,002,003,004,005,%s", digits);
        snprintf(base91, sizeof(base91), "K1ABC-1>APRS:!4903.50N/07201.75W>|ss1122334455%c%c|",
                 '!' + base91Value / 91, '!' + base91Value % 91);

        pbuf_t frame{};
        parseFrame(definition, frame);
        assert((frame.flags & F_BITS) && frame.telemetry.bitsFlag == expected);
        receive(definition);
        parseFrame(sample, frame);
        assert((frame.flags & F_TLM) && frame.telemetry.bits_set && frame.telemetry.bits == expected);
        auto row = snapshot(receive(sample), sample);
        assert(row.BITS_FLAG == expected && row.bits_valid && row.BITS == expected);
        assert(row.seq == 1 && row.VAL[0] == 1 && row.VAL[4] == 5);
        checkDigitalRender(row, digits);

        parseFrame(base91, frame);
        assert((frame.flags & F_B91TLM) && frame.b91_bits && frame.telemetry.bits_set);
        assert(frame.telemetry.bits == base91Value && frame.b91_ch == 5);
        row = snapshot(receive(base91), base91);
        assert(row.BITS_FLAG == expected && row.bits_valid && row.BITS == expected);
        assert(row.seq == 7544 && row.VAL[0] == 1472 && row.VAL[4] == 1840);
        checkDigitalRender(row, digits);

        row = snapshot(receive(definition), definition);
        assert(row.BITS_FLAG == expected && row.bits_valid && row.BITS == expected);
        assert(row.seq == 7544 && row.VAL[0] == 1472 && row.VAL[4] == 1840);
        assert(!strcmp(row.PARM[0], "Temp") && !strcmp(row.UNIT[0], "C"));
        assert(row.EQNS_FLAG && row.EQNS[1] == 2 && row.EQNS[2] == 1);
        checkDigitalRender(row, digits);

        const char *newer = "K1ABC-1>APRS:T#002,005,004,003,002,001,00000000";
        const int idx = receive(newer);
        row = snapshot(idx, newer);
        assert(row.bits_valid && row.BITS == 0 && row.seq == 2);
        assert(overlayTelemetry(row, base91, strlen(base91), frame));
        assert(row.bits_valid && row.BITS == expected && row.seq == 7544);
        checkDigitalRender(row, digits);
        assert(!displayTelemetry(row, base91, strlen(base91), frame));
        assert(row.bits_valid && row.BITS == expected && row.seq == 7544);
        row = snapshot(idx, newer);
        assert(row.bits_valid && row.BITS == 0 && row.seq == 2);
    }

    resetTables();
    const char *wrapped = "N0GW>APRS:}K1ABC-1>APRS:!4903.50N/07201.75W>|ss1122334455!\"|";
    const int gateway = receive(wrapped);
    auto row = snapshot(gateway, wrapped);
    assert(!strcmp(row.owner.callsign, "K1ABC-1") && row.bits_valid && row.BITS == 0x80);
    assert(!strcmp(records[gateway].calsign, "N0GW") && records[gateway].channel);
    pbuf_t enclosed{};
    parseFrame(wrapped, enclosed);
    assert(enclosed.telemetry.bits == 1 && *enclosed.info_start == '!');
    assert(!strncmp(enclosed.srccall_end + 1, "APRS:", 5));
    const char *rf = "K1ABC-1>APRS:T#003,001,002,003,004,005,00000001";
    const int rfIdx = receive(rf, false);
    row = snapshot(rfIdx, rf);
    assert(row.bits_valid && row.BITS == 1 && row.seq == 3);
    assert(!records[rfIdx].channel && records[rfIdx].rf.rfch == 1);
    assert(records[rfIdx].rf.rssi == -90 && records[rfIdx].rf.snr == 5 && records[rfIdx].rf.freqErr == 30);
    assert(overlayTelemetry(row, wrapped, strlen(wrapped), enclosed));
    checkDigitalRender(row, "10000000");
    row = snapshot(rfIdx, rf);
    assert(row.bits_valid && row.BITS == 1 && row.seq == 3);

    const char *samples[] = {
        "K1ABC-1>APRS:T#001,001,002,003,004,005,00000000",
        "K1ABC-1>APRS:!4903.50N/07201.75W>|ss1122334455!!|",
        "K1ABC-1>APRS:T#001,001,002,003,004,005",
        "K1ABC-1>APRS:T#001,001,002,003,004,005,",
        "K1ABC-1>APRS:!4903.50N/07201.75W>|ss1122334455|",
    };
    for (unsigned i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i)
    {
        pbuf_t frame{};
        parseFrame(samples[i], frame);
        assert(frame.telemetry.bits_set == (i < 2));
        row = snapshot(receive(samples[i]), samples[i]);
        assert(row.bits_valid == (i < 2) && row.BITS == 0);
        checkDigitalRender(row, i < 2 ? "00000000" : nullptr);
        displayTelemetry(row, samples[i], strlen(samples[i]), frame);
        checkDigitalRender(row, i < 2 ? "00000000" : nullptr);
    }
    const char *definition = "K1ABC-1>APRS::K1ABC-1  :BITS.11111111,";
    row = snapshot(receive(definition), definition);
    assert(!row.bits_valid && row.BITS == 0 && row.BITS_FLAG == 255);
    checkDigitalRender(row, nullptr);
    resetTables();
}

static void testDigitalFields()
{
    resetTables();
    pbuf_t frame{};
    const char *definitions[] = {
        "K1ABC-1>APRS::K1ABC-1  :BITS.10000000",
        "K1ABC-1>APRS::K1ABC-1  :BITS.10000000,",
        "K1ABC-1>APRS::K1ABC-1  :BITS.10000000,Status",
        "K1ABC-1>APRS::K1ABC-1  :BITS.10000000,Status ",
        "K1ABC-1>APRS::K1ABC-1  :BITS.10000000 ",
    };
    for (const char *line : definitions)
    {
        parseFrame(line, frame);
        assert((frame.flags & F_BITS) && frame.telemetry.bitsFlag == 128);
        const auto row = snapshot(receive(line), line);
        assert(row.BITS_FLAG == 128 && !row.bits_valid);
    }
    const char *incompleteDefinitions[] = {
        "K1ABC-1>APRS::K1ABC-1  :BITS.1000000",
        "K1ABC-1>APRS::K1ABC-1  :BITS.1000000,Status",
        "K1ABC-1>APRS::K1ABC-1  :BITS.100000000,Status",
        "K1ABC-1>APRS::K1ABC-1  :BITS.1000000?,Status",
        "K1ABC-1>APRS::K1ABC-1  :BITS.,10000000",
    };
    for (const char *line : incompleteDefinitions)
    {
        parseFrame(line, frame);
        assert(!(frame.flags & F_BITS));
        receive(line);
    }
    const char *comments[] = {
        "K1ABC-1>APRS:T#001,001,002,003,004,005,10000000Status",
        "K1ABC-1>APRS:T#001,001,002,003,004,005,10000000,Status",
        "K1ABC-1>APRS:T#001,001,002,003,004,005,100000001st station",
    };
    const char *expectedComments[] = {"Status", ",Status", "1st station"};
    unsigned commentIndex = 0;
    for (const char *line : comments)
    {
        for (bool includeNul : {false, true})
        {
            parseFrame(line, frame, includeNul);
            assert(frame.telemetry.bits_set && frame.telemetry.bits == 128);
            assert(frame.comment_len == strlen(expectedComments[commentIndex]));
            assert(!memcmp(frame.comment, expectedComments[commentIndex], frame.comment_len));
            assert(!strcmp(frame.data, line));
        }
        ++commentIndex;
        const auto row = snapshot(receive(line), line);
        assert(row.bits_valid && row.BITS == 128 && row.BITS_FLAG == 128);
    }
    const char *absentDigital[] = {
        "K1ABC-1>APRS:T#001,001,002,003,004,005,1000000",
        "K1ABC-1>APRS:T#001,001,002,003,004,005,1000000,Status",
        "K1ABC-1>APRS:T#001,001,002,003,004,005,1000000?,Status",
        "K1ABC-1>APRS:T#001,001,002,003,004,005,,10000000",
    };
    for (const char *line : absentDigital)
    {
        parseFrame(line, frame);
        assert((frame.flags & F_TLM) && !frame.telemetry.bits_set);
        const auto row = snapshot(receive(line), line);
        assert(!row.bits_valid && row.BITS == 0 && row.BITS_FLAG == 128);
    }
    // A shorter sample following a comment must have neither a comment nor digital bits.
    const char *shorter = "K1ABC-1>APRS:T#001,001,002,003,004,005";
    for (bool includeNul : {false, true})
    {
        parseFrame(comments[0], frame, includeNul);
        assert(frame.comment && frame.comment_len == 6 && frame.telemetry.bits_set);
        parseFrame(shorter, frame, includeNul);
        assert(!frame.comment && !frame.comment_len && !frame.telemetry.bits_set);
        assert(frame.telemetry.val[0] == 1 && frame.telemetry.val[4] == 5);
    }
    const char *mic[] = {
        "K1ABC-1>APRS:T#MIC,001,002,003,004,005,10000000",
        "K1ABC-1>APRS:T#MIC001,002,003,004,005,10000000",
    };
    for (const char *line : mic)
    {
        parseFrame(line, frame);
        assert((frame.flags & F_TLM) && frame.telemetry.seq == 0);
        assert(frame.telemetry.bits_set && frame.telemetry.bits == 128);
        auto row = snapshot(receive(line), line);
        assert(row.seq == 0 && row.bits_valid && row.BITS == 128);
        for (unsigned i = 0; i < 5; ++i)
        {
            assert(frame.telemetry.val[i] == i + 1);
            assert(row.VAL[i] == i + 1);
        }
    }
    const char *vendor = "K1ABC-1>APRS:T#123,1.25,-2.5,3.75,4.5,5.25,01000000";
    parseFrame(vendor, frame);
    assert(frame.telemetry.seq == 123 && frame.telemetry.bits_set && frame.telemetry.bits == 64);
    assert(frame.telemetry.val[0] == 1.25 && frame.telemetry.val[1] == -2.5);
    assert(frame.telemetry.val[2] == 3.75 && frame.telemetry.val[3] == 4.5 && frame.telemetry.val[4] == 5.25);
    static_assert(fw::aprs::telemetryBit(0x80, 0) && fw::aprs::telemetryBit(1, 7));
    static_assert(!fw::aprs::telemetryBit(255, 8) && !fw::aprs::telemetryBit(255, UINT32_MAX));
    resetTables();
}

static void testParserPointers()
{
    pbuf_t direct{}, wrapped{};
    const char *mice = "W1AW>490350-1,WIDE1-1:`dAAABC>/X|ss1122334455|";
    const char *wrappedMice = "W1AW>APRS:}W1AW>490350-1,WIDE1-1:`dAAABC>/X|ss1122334455|";
    parseFrame(mice, direct);
    parseFrame(wrappedMice, wrapped);
    assert(wrapped.flags == direct.flags && (wrapped.flags & F_B91TLM));
    assert(wrapped.lat == direct.lat && wrapped.lng == direct.lng);
    assert(wrapped.telemetry.seq == direct.telemetry.seq && wrapped.telemetry.val[4] == direct.telemetry.val[4]);
    assert(!strncmp(wrapped.srccall_end + 1, "490350-1", 8));
    assert(*wrapped.dstcall_end_or_ssid == '-' && *wrapped.dstcall_end == ',');
    assert(*wrapped.info_start == '`');

    parseFrame("W1AW>APRS:_12201200c180s005g010t050S123L045", direct);
    parseFrame("W1AW>APRS:}K1ABC>APRS:_12201200c180s005g010t050S123L045", wrapped);
    assert(wrapped.wx_report.flags == direct.wx_report.flags && wrapped.wx_report.snow == 123);
    assert(wrapped.wx_report.luminosity == 45 && *wrapped.info_start == '_');
    parseFrame("W1AW>APRS:}K1ABC>APRS::W1AW-1   :PARM.RxTraffic,Speed", wrapped);
    assert(wrapped.dstname == wrapped.info_start + 1 && wrapped.dstname_len == 6);
    assert(!memcmp(wrapped.dstname, "W1AW-1   ", 9));
}

static void testConcurrentPublishers()
{
    resetTables();
    const char *a = "W1AW-1>APRS:T#001,042,005,011,031,041,01000000";
    const char *b = "W1AW-2>APRS:T#002,081,015,012,032,042,10000000";
    std::atomic<bool> start{false};
    auto writer = [&](const char *line, const char *name, unsigned seq, float first, float second,
                      float third, float fourth, float fifth, uint8_t bits) {
        while (!start.load()) {}
        for (int i = 0; i < 10000; ++i)
        {
            receive(line);
            pbuf_t frame{};
            parseFrame(line, frame);
            TelemetryType row{};
            assert(displayTelemetry(row, line, strlen(line), frame));
            assert(!strcmp(row.owner.callsign, name) && row.seq == seq);
            assert(row.VAL[0] == first && row.VAL[1] == second && row.VAL[2] == third);
            assert(row.VAL[3] == fourth && row.VAL[4] == fifth && row.BITS == bits);
        }
    };
    std::thread w1(writer, a, "W1AW-1", 1, 42, 5, 11, 31, 41, 64);
    std::thread w2(writer, b, "W1AW-2", 2, 81, 15, 12, 32, 42, 128);
    start = true;
    for (int i = 0; i < 10000; ++i)
    {
        pkgListType record{};
        TelemetryType row{};
        char raw[300];
        if (!snapshotPacket(i % PKGLISTSIZE, record, raw, sizeof(raw), &row))
            continue;
        assert(record.tlm >= 0 && !strcmp(row.owner.callsign, record.calsign));
        if (!strcmp(raw, a))
            assert(row.seq == 1 && row.VAL[0] == 42 && row.VAL[4] == 41);
        else
            assert(!strcmp(raw, b) && row.seq == 2 && row.VAL[0] == 81 && row.VAL[4] == 42);
    }
    w1.join();
    w2.join();
    for (const auto &row : telemetry)
    {
        if (!strcmp(row.owner.callsign, "W1AW-1"))
            assert(row.VAL[0] == 42 && row.VAL[4] == 41 && row.BITS == 64);
        if (!strcmp(row.owner.callsign, "W1AW-2"))
            assert(row.VAL[0] == 81 && row.VAL[4] == 42 && row.BITS == 128);
    }
    resetTables();
}

// Two producers with their own workspace, each alternating a long packet with
// a short one of the first and the last station in a full telemetry cache.
static void testWorkspaceReuse()
{
#if PKGLISTSIZE > 4
    resetTables();
    char line[64];
    for (int i = 0; i < TLMLISTSIZE; ++i)
    {
        snprintf(line, sizeof(line), "K%d>APRS:T#001,001,002,003,004,005", i);
        receive(line);
    }
    // Keep the cache and give the history rows to the stations of this test.
    for (auto &record : records)
    {
        std::free(record.raw);
        record = {};
    }
    std::atomic<int> warm{0};
    std::atomic<bool> start{false};
    auto producer = [&](int station) {
        const std::string call = "K" + std::to_string(station);
        const std::string longLine = call + ">APRS::" + call + std::string(9 - call.size(), ' ') +
            ":PARM.First,Second,Third,Fourth,Fifth,B1,B2,B3,B4,B5,B6,B7,B8";
        // Both share a history row, which is allocated again when the length changes.
        std::string values = call + ">APRS:T#003,011,012,013,014,015,10000000";
        values.resize(longLine.size(), 'x');
        const std::string status = call + ">APRS:>|ss112233| status";
        const auto send = [&](const std::string &text) { return receive(text.c_str()); };
        send(longLine);
        send(values);
        send(status);
        ++warm;
        while (!start.load()) {}
        for (int i = 0; i < 5000; ++i)
        {
            auto row = snapshot(send(longLine), longLine.c_str());
            assert(!strcmp(row.owner.callsign, call.c_str()) && !strcmp(row.PARM[4], "Fifth"));
            row = snapshot(send(values), values.c_str());
            assert(row.seq == 3 && row.VAL[4] == 15 && row.bits_valid && row.BITS == 128 && row.ch_mask == 31);
            row = snapshot(send(status), status.c_str());
            assert(row.seq == 7544 && row.VAL[0] == 1472 && row.VAL[2] == 1656 && !row.VAL[3] && !row.VAL[4]);
            assert(!row.bits_valid && !row.BITS && row.ch_mask == 7 && !strcmp(row.PARM[4], "Fifth"));
        }
    };
    std::thread first(producer, 0), last(producer, TLMLISTSIZE - 1);
    while (warm != 2) {}
    resizeCalls = 0;
    start = true;
    first.join();
    last.join();
    assert(resizeCalls == 0);
    assert(!strcmp(telemetry[0].owner.callsign, "K0"));
    resetTables();
#endif
}

void testTelemetryMetadataFields();
void testComments();
void testMessages();
void testWeatherUI();

// The sender of a line from APRS-IS, whose SSID may have letters or be above 15.
static void sourceCalls()
{
    const auto source = [](const std::string &line) {
        char call[10];
        return fw::aprs::sourceCall(fw::aprs::tnc2Payload(line.data(), line.size(), false), call) ? std::string(call) : "";
    };
    for (const char *call : {"WHO-IS", "W1A", "W1AW", "W1AW-15", "W1AW-31", "HS5TQA-DV", "EL-F5ZXY", "K1ABC-3"})
        assert(source(std::string(call) + ">APRS,TCPIP*,qAC,SERVER::K1ABC-3  :hello") == call);
    assert(source("WHO-IS>APRS:}K1ABC>APRS:>inner") == "WHO-IS");
    for (const char *line : {"HS5TQA-100>APRS:>x", "W1>APRS:>x", "-W1AW>APRS:>x", "W1AW->APRS:>x", "W1AW B>APRS:>x", "W1AW*>APRS:>x",
                             "W1_W>APRS:>x", ">APRS:>x", "W1AW>:>x", "W1AW:>x", "W1AW>APRS", "W1AW>APRS:", "W1AW,WIDE1>APRS:>x", ""})
        assert(source(line).empty());
}

int main()
{
    sourceCalls();
    const rfRxInfoType info{1, -90, 5, 30};
    auto &record = records[0];
    StationRow top[6];
    assert(!snapshotStations(top, true));
#if PKGLISTSIZE == 1
    char line[] = "W1AW>APRS:>First";
    failResize = true;
    assert(pkgListUpdate(workspace, "W1AW", line, FILTER_STATUS, false, &info) == -1);
    assert(!record.raw && !record.pkg && !packetHistoryVersion());
    failResize = false;
    assert(pkgListUpdate(workspace, "W1AW", line, FILTER_STATUS, false, &info) == 0);
    char *owned = record.raw;
    line[0] = 'X';
    assert(!strcmp(owned, "W1AW>APRS:>First") && record.length == sizeof(line));
    resizeCalls = 0;
    failResize = true;
    assert(pkgListUpdate(workspace, "W1AW", "W1AW>APRS:>Again", FILTER_STATUS, false, &info) == 0);
    assert(resizeCalls == 0 && record.raw == owned && record.pkg == 2);
    assert(!strcmp(owned, "W1AW>APRS:>Again"));

    const rfRxInfoType other{2, -50, 2, 40};
    assert(pkgListUpdate(workspace, "W1AW", "W1AW>APRS:>A status longer than its row", FILTER_STATUS, false, &other) == -1);
    assert(pkgListUpdate(workspace, "N0CALL", "N0CALL>APRS:>New source of a longer line", FILTER_STATUS, true) == -1);
    assert(resizeCalls == 2 && record.raw == owned && record.length == sizeof(line));
    assert(record.pkg == 2 && !strcmp(record.calsign, "W1AW"));
    assert(!record.channel && record.rf.rfch == 1 && record.rf.rssi == info.rssi);
    assert(!strcmp(record.raw, "W1AW>APRS:>Again"));
    failResize = false;
    assert(pkgListUpdate(workspace, "N0CALL", "N0CALL>APRS:>New source of a longer line", FILTER_STATUS, true) == 0);
    assert(!strcmp(record.calsign, "N0CALL") && record.pkg == 1 && record.channel);
    assert(!strcmp(record.raw, "N0CALL>APRS:>New source of a longer line"));
    assert(packetHistoryVersion() == 3);
    // Shorter and longer texts use the storage again, also for another station.
    owned = record.raw;
    resizeCalls = 0;
    failResize = true;
    for (const char *text : {"W1AW>APRS:>1", "W1AW>APRS:>A status of forty-odd characters", "N0CALL>APRS:>"})
    {
        const std::string call(text, strchr(text, '>') - text);
        assert(pkgListUpdate(workspace, call.c_str(), text, FILTER_STATUS, false, &info) == 0);
        assert(record.raw == owned && !strcmp(record.raw, text) && record.length == strlen(text) + 1);
    }
    assert(!resizeCalls && record.capacity == 64);
    // The storage holds 64 bytes with the NUL, and not one more.
    std::string full = "N0CALL>APRS:>";
    full.resize(63, 'x');
    assert(pkgListUpdate(workspace, "N0CALL", full.c_str(), FILTER_STATUS, false, &info) == 0);
    assert(!resizeCalls && record.raw == owned && record.raw == full && record.length == 64);
    assert(pkgListUpdate(workspace, "N0CALL", (full + "x").c_str(), FILTER_STATUS, false, &info) == -1);
    assert(resizeCalls == 1 && record.raw == owned && record.raw == full && record.length == 64);
    assert(pkgListUpdate(workspace, "N0CALL", "N0CALL>APRS:>", FILTER_STATUS, false, &info) == 0);
    resizeCalls = 0;
    // A line that needs more keeps the old row when there is no memory.
    const std::string longest = "N0CALL>APRS:>" + std::string(350, 'x');
    assert(pkgListUpdate(workspace, "N0CALL", longest.c_str(), FILTER_STATUS, false, &info) == -1);
    assert(record.raw == owned && record.capacity == 64 && !strcmp(owned, "N0CALL>APRS:>"));
    failResize = false;
    assert(pkgListUpdate(workspace, "N0CALL", longest.c_str(), FILTER_STATUS, false, &info) == 0);
    assert(record.raw == longest && record.capacity == 384 && resizeCalls == 2);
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
    resetTables();
#endif
#if PKGLISTSIZE > 1
    // A callsign without SSID must not inherit a different station's metadata.
    assert(pkgListUpdate(workspace, "W1AW-1", "W1AW-1>APRS:>First", FILTER_STATUS, false, &info) == 0);
    assert(pkgListUpdate(workspace, "W1AW", "W1AW>APRS:>Second", FILTER_STATUS, false, &info) == 1);
    assert(!strcmp(records[0].calsign, "W1AW-1") && !strcmp(records[1].calsign, "W1AW"));
    assert(pkgListUpdate(workspace, "W1AW", "W1AW>APRS:)HOME!1", FILTER_ITEM, false, &info) == 2);
    assert(pkgListUpdate(workspace, "W1AW", "W1AW>APRS:)HOME2!2", FILTER_ITEM, false, &info) == 3);
    assert(pkgListUpdate(workspace, "W1AW", "W1AW>APRS:)HOME!3", FILTER_ITEM, false, &info) == 2);
    for (auto &item : records)
    {
        std::free(item.raw);
        item = {};
    }
#endif
    const char *parm = "W1AW>APRS::W1AW     :PARM.RxTraffic";
    const char *data = "W1AW>APRS:T#001,042,000,000,000,000,00000000";
    assert(pkgListUpdate(workspace, "W1AW", parm, FILTER_STATUS, false, &info) == 0);
    assert(pkgListUpdate(workspace, "W1AW", data, FILTER_STATUS, false, &info) == 0);
    pkgListType copy{};
    char raw[100];
    TelemetryType tlm{};
    assert(snapshotPacket(0, copy, raw, sizeof(raw), &tlm));
    assert(copy.raw == raw && !strcmp(raw, data));
    assert(copy.tlm == 0 && !strcmp(tlm.PARM[0], "RX") && tlm.VAL[0] == 42);
    pbuf_t older{};
    const char *olderRaw = "W1AW>APRS:T#000,021,000,000,000,000,00000000";
    strcpy(older.data, olderRaw);
    older.packet_len = strlen(older.data);
    older.buf_len = sizeof(older.data);
    older.srccall_end = strchr(older.data, '>');
    older.dstcall_end = older.dstcall_end_or_ssid = strchr(older.data, ':');
    older.info_start = older.dstcall_end + 1;
    ParseAPRS parser;
    assert(parser.parse_aprs(&older));
    TelemetryType view{};
    assert(displayTelemetry(view, olderRaw, strlen(olderRaw), older));
    assert(view.VAL[0] == 21 && !strcmp(view.PARM[1], "CH2"));
    assert(telemetry[0].VAL[0] == 42 && !telemetry[0].PARM[1][0]);
    const char *a = "W1AW>APRS:>A", *b = "W1AW>APRS:>Long frame";
    const rfRxInfoType second{1, -55, 6, 11};
    assert(pkgListUpdate(workspace, "W1AW", a, FILTER_STATUS, false, &info) == 0);
    assert(!strcmp(copy.raw, data));
    auto writer = [&](const char *line, const rfRxInfoType *rf) {
        for (int i = 0; i < 10000; ++i)
            assert(pkgListUpdate(workspace, "W1AW", line, FILTER_STATUS, false, rf) == 0);
    };
    std::thread first(writer, a, &info), next(writer, b, &second);
    for (int i = 0; i < 10000; ++i)
    {
        assert(snapshotPacket(0, copy, raw, sizeof(raw), nullptr));
        assert(copy.length == strlen(raw) + 1);
        assert(!strcmp(raw, copy.rf.rssi == info.rssi ? a : b));
        assert(copy.rf.snr == (copy.rf.rssi == info.rssi ? info.snr : second.snr));
    }
    first.join();
    next.join();
    assert(record.pkg == 20003);
    std::free(record.raw);
    record = {};
    testTelemetryOwners();
    testDefinitionHints();
    testMutatedDefinitionOwner();
    testRFAndOverlay();
#if PKGLISTSIZE > 1
    testRowsPerRadio();
#endif
    testEviction();
    testSignals();
    testFullTelemetryCache();
    testBase91Owners();
    testDigitalTelemetry();
    testDigitalFields();
    testParserPointers();
    testConcurrentPublishers();
    testWorkspaceReuse();
    testTelemetryMetadataFields();
    resetTables();
    testComments();
    resetTables();
    testMessages();
    resetTables();
    testWeatherUI();
    resetTables();
    puts("History ownership, reuse and failed resize recovery passed");
}
