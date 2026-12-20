// Host-only fixture for the TLM0 producer and its actual TX queue consumer.
#include <algorithm>
#include <array>
#include <cassert>
#include <mutex>
#include <string>
#include <vector>
#include "aprs/telemetry_internal.h"
#include "aprs/tx_internal.h"
#include "app/statistics.h"
#include "board/power_state.h"
#include "network/aprs_is.h"
#include "NetworkUdp.h"
#include "LibAPRSesp.h"

using Lines = std::vector<std::string>;
static uint32_t nowMs = 3000;
static std::mutex queueLock;
const SemaphoreHandle_t txQueueMutex = &queueLock;
DigiHistory digiHistory;
Configuration config;
statusType status, statOld;
dataTLMType systemTLM;
uint8_t Sleep_Activate;
unsigned long StandByTick;
long timeSleep;
float VBat;
std::atomic<bool> ax25_stateTx{false};
static bool rf2Busy;
static txQueueType slots[PKGTXSIZE];
txQueueType *txQueue = slots;

static Socket socketMock;
NetworkUDP aprsUDP;
static unsigned fullWarnings, writeAttempts;
static Lines rf1, rf2, internet;
static std::vector<std::pair<uint8_t, std::string>> events;
static const std::string filler = "N0FILL>APRS:FILLER";
static std::string caseName;
static unsigned passed, failed, errors;

#define CHECK(condition) check((condition), #condition, __LINE__)
static void check(bool condition, const char *expression, int line)
{
    if (condition) return;
    printf("FAIL %s line=%d: %s\n", caseName.c_str(), line, expression);
    ++errors;
}
static void finishCase()
{
    if (errors) ++failed;
    else ++passed;
    errors = 0;
}

uint32_t millis() { return nowMs; }
float temperatureRead() { return 0; }
void warn(const char *fmt, ...)
{
    assert(!strcmp(fmt, "TX queue full"));
    ++fullWarnings;
}

bool aprsUplinkActive() { return socketMock.connected(); }
bool aprsFeedActive() { return socketMock.connected(); }
static void record(uint8_t dest, Lines &lines, const char *data, size_t len)
{
    assert(strlen(data) == len);
    lines.emplace_back(data, len);
    events.emplace_back(dest, lines.back());
}
bool aprsWriteLine(const char *data, size_t len)
{
    ++writeAttempts;
    if (!socketMock.writeLine(data, len)) return false;
    record(INET_CHANNEL, internet, data, len);
    return true;
}
bool aprsWriteLine(const char *data) { return aprsWriteLine(data, strlen(data)); }

void APRS_sendTNC2Pkt(uint8_t *data, size_t len)
{
    assert(!ax25_stateTx);
    record(RF_CHANNEL, rf1, reinterpret_cast<const char *>(data), len);
    ax25_stateTx = true;
}

#ifdef RF2
bool APRS_rf2TxBusy() { return rf2Busy; }
void APRS_sendTNC2Pkt2(uint8_t *data, size_t len)
{
    assert(!rf2Busy);
    record(RF2_CHANNEL, rf2, reinterpret_cast<const char *>(data), len);
    rf2Busy = true;
}
#endif

static void tick()
{
#include "tick.inc"
}

static void reset(uint8_t mask, unsigned occupied = 0)
{
    config = {};
#include "defaults.inc"
    config.tlm0_en = true;
    strcpy(config.tlm0_mycall, "N0CALL");
    config.tlm0_ssid = 1;
    config.tlm0_2rf = mask & RF_CHANNEL;
    config.tlm0_2inet = mask & INET_CHANNEL;
#ifdef RF2
    config.tlm0_2rf2 = mask & RF2_CHANNEL;
    config.rf1_en = true;
    config.rf1_mode = RF_MODE_LoRa;
#endif
    config.igate_en = config.rf_en = true;
    config.rf_mode = RF_MODE_LoRa;
    config.aprs_port = 24580;
    config.tx_timeslot = 100;

    systemTLM = {};
    status = statOld = {};
    status.dropCount = statOld.dropCount = 7;
    Sleep_Activate = ACTIVATE_TELEMETRY;
    StandByTick = 0;
    nowMs += 1000;
    memset(slots, 0, sizeof(slots));
    socketMock = Socket{};
    aprsUDP = NetworkUDP{};
    fullWarnings = writeAttempts = 0;
    rf1.clear();
    rf2.clear();
    internet.clear();
    events.clear();
    ax25_stateTx = rf2Busy = false;

    for (unsigned i = 0; i < occupied; ++i)
        assert(pkgTxPush(filler.c_str(), filler.size(), 0, INET_CHANNEL));
}

static Lines expectedBurst(bool linkUp)
{
    return {
        "N0CALL-1>APE32L::N0CALL-1 :PARM.RF->INET,INET->RF,Repeater,AllCount,AllDrop,IGATE,DIGI,WX,SAT,INET,VPN,4G,MQTT ",
        "N0CALL-1>APE32L::N0CALL-1 :UNIT.Pkts,Pkts,Pkts,Pkts,Pkts,En,En,En,En,ON,ON,ON,ON ",
        "N0CALL-1>APE32L::N0CALL-1 :EQNS.0,1,0,0,1,0,0,1,0,0,1,0,0,1,0 ",
        "N0CALL-1>APE32L::N0CALL-1 :BITS.11111111,SYSTEM STATUS ",
        linkUp ? "N0CALL-1>APE32L:T#001,000,000,000,000,000,10001000"
               : "N0CALL-1>APE32L:T#001,000,000,000,000,000,10000000"
    };
}

static bool sameLines(Lines actual, Lines expected)
{
    std::sort(actual.begin(), actual.end());
    std::sort(expected.begin(), expected.end());
    return actual == expected;
}

static void expectQueued(uint8_t mask, const Lines &expected, unsigned occupied = 0)
{
    Lines actual;
    unsigned fillers = 0;
    for (const auto &entry : slots)
    {
        if (!entry.Channel) continue;
        CHECK(entry.length == strlen(entry.Info));
        CHECK(entry.Delay == 0);
        if (entry.Info == filler)
        {
            ++fillers;
            CHECK(entry.Channel == INET_CHANNEL);
            continue;
        }
        actual.emplace_back(entry.Info, entry.length);
        CHECK(entry.Channel == mask);
    }
    CHECK(fillers == occupied);
    CHECK(sameLines(actual, expected));
}

static void scan(uint32_t delta = 200)
{
    nowMs += delta;
    pkgTxSend();
    if (ax25_stateTx)
    {
        aprs_tx_callback(true);
        ax25_stateTx = false;
    }
    rf2Busy = false;
}

static void drain()
{
    for (int i = 0; i < 20 && !txIdle(); ++i)
        scan();
    CHECK(txIdle());
}

static void expectDelivered(uint8_t mask, const Lines &accepted, unsigned occupied)
{
    Lines expectedInet(occupied, filler);
    if (mask & INET_CHANNEL)
        expectedInet.insert(expectedInet.end(), accepted.begin(), accepted.end());
    CHECK(sameLines(internet, expectedInet));
    CHECK(sameLines(rf1, mask & RF_CHANNEL ? accepted : Lines{}));
    CHECK(sameLines(rf2, mask & RF2_CHANNEL ? accepted : Lines{}));
    if ((mask & (RF_CHANNEL | INET_CHANNEL)) == (RF_CHANNEL | INET_CHANNEL))
    {
        for (const auto &line : accepted)
        {
            auto rf = std::find(events.begin(), events.end(), std::make_pair(uint8_t(RF_CHANNEL), line));
            auto inet = std::find(events.begin(), events.end(), std::make_pair(uint8_t(INET_CHANNEL), line));
            CHECK(rf != events.end() && inet != events.end() && rf < inet);
        }
    }
}

static void testBurst(uint8_t mask, unsigned occupied)
{
    caseName = "burst mask=" + std::to_string(mask) + " occupied=" + std::to_string(occupied);
    reset(mask, occupied);
#ifndef RF2
    mask &= ~RF2_CHANNEL;
#endif
    auto accepted = expectedBurst(true);
    const unsigned count = mask ? std::min<unsigned>(accepted.size(), PKGTXSIZE - occupied) : 0;
    accepted.resize(count);
    const uint32_t before = nowMs;
    tick();
    CHECK(writeAttempts == 0 && internet.empty() && rf1.empty() && rf2.empty());
    CHECK(fullWarnings == (mask ? 5 - count : 0));
    CHECK(status.dropCount == 7);
    CHECK(systemTLM.ParmTimeout == before + 3600000);
    CHECK(systemTLM.TeleTimeout == before + 600000);
    CHECK(StandByTick == before + 5000 && !(Sleep_Activate & ACTIVATE_TELEMETRY));
    expectQueued(mask, accepted, occupied);
    // A second scheduler iteration at the same time cannot create a new burst.
    tick();
    expectQueued(mask, accepted, occupied);
    drain();
    expectDelivered(mask, accepted, occupied);
    CHECK(writeAttempts == occupied + ((mask & INET_CHANNEL) ? count : 0));
    drain();
    expectDelivered(mask, accepted, occupied);
    finishCase();
}

static void testLink(bool expires)
{
    caseName = expires ? "no-session expiry" : "no-session recovery";
    reset(INET_CHANNEL);
    socketMock.up = false;
    const auto accepted = expectedBurst(false);
    tick();
    CHECK(writeAttempts == 0);
    expectQueued(INET_CHANNEL, accepted);
    scan();
    CHECK(writeAttempts == 0 && internet.empty());
    expectQueued(INET_CHANNEL, accepted);
    if (expires)
    {
        scan(60001);
        CHECK(txIdle() && internet.empty() && writeAttempts == 0);
    }
    else
    {
        socketMock.up = true;
        drain();
        expectDelivered(INET_CHANNEL, accepted, 0);
        CHECK(writeAttempts == accepted.size());
    }
    CHECK(fullWarnings == 0 && status.dropCount == 7);
    finishCase();
}

static void testFailure()
{
    caseName = "short socket write then reconnect";
    reset(INET_CHANNEL);
    const auto accepted = expectedBurst(true);
    socketMock.remaining = 4;
    tick();
    CHECK(writeAttempts == 0 && socketMock.up);
    expectQueued(INET_CHANNEL, accepted);
    scan();
    CHECK(!socketMock.up && socketMock.output.size() == 4);
    CHECK(writeAttempts == 1 && internet.empty());
    expectQueued(INET_CHANNEL, accepted);
    socketMock = Socket{};
    drain();
    expectDelivered(INET_CHANNEL, accepted, 0);
    CHECK(writeAttempts == accepted.size() + 1);
    CHECK(fullWarnings == 0 && status.dropCount == 7);
    finishCase();
}

static void testPolicy()
{
    caseName = "all channels expired before handoff";
    constexpr uint8_t all = RF_CHANNEL | INET_CHANNEL | RF2_CHANNEL;
    reset(all);
    tick();
    scan(60001);
    CHECK(txIdle());
    CHECK(writeAttempts == 0);
    expectDelivered(0, {}, 0);
    finishCase();

    caseName = "all services disabled before handoff";
    reset(all);
    tick();
    config.igate_en = config.rf_en = false;
#ifdef RF2
    config.rf1_en = false;
#endif
    drain();
    CHECK(writeAttempts == 0);
    expectDelivered(0, {}, 0);
    finishCase();
}

static void testHeader(uint8_t ssid, uint8_t path, const char *metadata, const char *data)
{
    caseName = "wire format ssid=" + std::to_string(ssid) + " path=" + std::to_string(path);
    reset(INET_CHANNEL);
    strcpy(config.tlm0_mycall, "HS5TQA");
    config.tlm0_ssid = ssid;
    config.tlm0_path = path;
    char parm[] = "PARM.Temp";
    char raw[] = "T#123,001,002,003,004,005,10101010";
    sendTelemetry_0(parm, true);
    sendTelemetry_0(raw, false);
    CHECK(writeAttempts == 0);
    expectQueued(INET_CHANNEL, {metadata, data});
    drain();
    expectDelivered(INET_CHANNEL, {metadata, data}, 0);
    CHECK(writeAttempts == 2);
    finishCase();
}

static void testCB()
{
    caseName = "CB UDP queue policy";
    reset(INET_CHANNEL);
    config.aprs_port = 14580;
    strcpy(config.tlm0_mycall, "1TEST");
    char raw[] = "T#123,001,002,003,004,005,10101010";
    sendTelemetry_0(raw, false);
    const std::string line = "1TEST-1>APE32L:T#123,001,002,003,004,005,10101010";
    CHECK(writeAttempts == 0);
    expectQueued(INET_CHANNEL, {line});
    drain();
    CHECK(aprsUDP.output == "user APRSCB pass 9123\n" + line + "\r\n");
    CHECK(internet.empty() && writeAttempts == 0);

    aprsUDP = NetworkUDP{};
    aprsUDP.up = false;
    sendTelemetry_0(raw, false);
    drain();
    CHECK(aprsUDP.output.empty() && internet.empty() && writeAttempts == 0);
    finishCase();
}

int main()
{
    for (uint8_t mask = 0; mask < 8; ++mask)
    {
        testBurst(mask, 0);
        testBurst(mask, PKGTXSIZE - 2);
        testBurst(mask, PKGTXSIZE);
    }
    testLink(false);
    testLink(true);
    testFailure();
    testPolicy();
    testHeader(0, 0, "HS5TQA>APE32L::HS5TQA   :PARM.Temp ",
                     "HS5TQA>APE32L:T#123,001,002,003,004,005,10101010");
    testHeader(15, 2, "HS5TQA-15>APE32L-2::HS5TQA-15:PARM.Temp ",
                      "HS5TQA-15>APE32L-2:T#123,001,002,003,004,005,10101010");
    testHeader(1, 8, "HS5TQA-1>APE32L,WIDE1-1::HS5TQA-1 :PARM.Temp ",
                     "HS5TQA-1>APE32L,WIDE1-1:T#123,001,002,003,004,005,10101010");
    testCB();
#ifdef RF2
    constexpr unsigned radios = 2;
#else
    constexpr unsigned radios = 1;
#endif
    printf("TLM0 slots=%d radios=%u passed=%u failed=%u\n", PKGTXSIZE, radios, passed, failed);
    return failed ? 1 : 0;
}
