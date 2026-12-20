// Host fixture for telemetry scheduler blocks and the actual TX queue consumer.
#include <algorithm>
#include <array>
#include <cassert>
#include <climits>
#include <mutex>
#include <string>
#include <vector>
#include "aprs/telemetry_internal.h"
#include "aprs/encoding.h"
#include "aprs/tx_internal.h"
#include "app/statistics.h"
#include "board/power_state.h"
#include "network/aprs_is.h"
#include "NetworkUdp.h"
#include "LibAPRSesp.h"
#include "sensor.h"

using Lines = std::vector<std::string>;
static uint32_t nowMs = 3000;
static std::mutex queueLock;
const SemaphoreHandle_t txQueueMutex = &queueLock;
DigiHistory digiHistory;
Configuration config;
statusType status, statOld;
dataTLMType systemTLM;
uint16_t TLM_SEQ, IGATE_TLM_SEQ, DIGI_TLM_SEQ;
uint16_t tx_interval;
int trkTlmInvCount, igateTlmInvCount, digiTlmInvCount;
SensorData sen[SENSOR_NUMBER];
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

// These blocks run only after a role has a position report to send.
static String tickTracker()
{
    String cmn;
#include "trk_tick.inc"
    return cmn;
}

static String tickIGate()
{
    String rawData = "POS";
#include "igate_tick.inc"
    return rawData;
}

static String tickDigi()
{
    String rawData = "POS";
#include "digi_tick.inc"
    return rawData;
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

static void expectTlm0Sample(const char *digits, unsigned int sequence)
{
    nowMs = systemTLM.TeleTimeout + 1;
    status.rf2inet += 42;
    status.inet2rf += 7;
    status.digiCount += 3;
    status.allCount += 9;
    status.dropCount += 2;
    const auto before = nowMs;
    const auto oldRF = rf1.size();
    const auto oldInet = internet.size();
    const std::string expected = std::string("N0CALL-1>APE32L:T#") + digits
                               + ",042,007,003,009,002,10001000";
    tick();
    CHECK(systemTLM.Sequence == sequence);
    CHECK(systemTLM.TeleTimeout == before + 600000);
    expectQueued(RF_CHANNEL | INET_CHANNEL, {expected});
    CHECK(rf1.size() == oldRF && internet.size() == oldInet);
    drain();
    CHECK(rf1.size() == oldRF + 1 && rf1.back() == expected);
    CHECK(internet.size() == oldInet + 1 && internet.back() == expected);
}

static void testTlm0Sequence()
{
    caseName = "T# consecutive sequences";
    reset(RF_CHANNEL | INET_CHANNEL);
    systemTLM.ParmTimeout = nowMs + 3600000;
    systemTLM.TeleTimeout = nowMs;
    systemTLM.Sequence = 997;
    tick();
    CHECK(systemTLM.Sequence == 997 && txIdle());
    expectTlm0Sample("998", 998);
    expectTlm0Sample("999", 999);
    expectTlm0Sample("000", 0);
    expectTlm0Sample("001", 1);
    finishCase();

    for (unsigned int retained : {0u, 999u, 1000u, UINT_MAX})
    {
        caseName = "T# retained sequence=" + std::to_string(retained);
        reset(RF_CHANNEL | INET_CHANNEL);
        systemTLM.ParmTimeout = nowMs + 3600000;
        systemTLM.TeleTimeout = nowMs;
        systemTLM.Sequence = retained;
        if (retained == 0)
            expectTlm0Sample("001", 1);
        else
        {
            expectTlm0Sample("000", 0);
            expectTlm0Sample("001", 1);
        }
        finishCase();
    }
}

struct RoleFixture
{
    const char *name;
    const char *prefix;
    uint16_t &sequence;
    int &intervalCount;
    uint8_t &interval;
    uint8_t (&sensors)[5];
    String (*tick)();
    const char *metadataHeader;
    uint8_t mask;
    std::array<uint32_t, 3> metadataDelay;
};

static const RoleFixture roles[] = {
    {"tracker", "", TLM_SEQ, trkTlmInvCount, config.trk_tlm_interval,
     config.trk_tlm_sensor, tickTracker, "N0TRK>APE32L::N0TRK    :", RF_CHANNEL, {5000, 10000, 15000}},
    {"igate", "POS", IGATE_TLM_SEQ, igateTlmInvCount, config.igate_tlm_interval,
     config.igate_tlm_sensor, tickIGate, "N0IG>APE32L::N0IG     :", INET_CHANNEL, {3000, 6000, 9000}},
    {"digi", "POS", DIGI_TLM_SEQ, digiTlmInvCount, config.digi_tlm_interval,
     config.digi_tlm_sensor, tickDigi, "N0DIG>APE32L::N0DIG    :", RF_CHANNEL | INET_CHANNEL, {6000, 11000, 16000}},
};

static void resetRoles()
{
    reset(0);
    TLM_SEQ = 41;
    IGATE_TLM_SEQ = 42;
    DIGI_TLM_SEQ = 43;
    tx_interval = 10;
    config.trk_slowinterval = 60;
    config.trk_smartbeacon = false;
    strcpy(config.trk_mycall, "N0TRK");
    strcpy(config.igate_mycall, "N0IG");
    strcpy(config.digi_mycall, "N0DIG");
    config.trk_loc2rf = config.igate_loc2inet = true;
    config.digi_loc2rf = config.digi_loc2inet = true;
    for (const auto &role : roles)
    {
        role.intervalCount = 0;
        role.interval = 3;
        role.sensors[0] = 1;
        role.sensors[1] = 2;
    }
    memset(sen, 0, sizeof(sen));
    sen[0].visable = sen[1].visable = true;
    sen[0].sample = -10;
    sen[1].sample = 8300;
}

static void expectRoleTick(const RoleFixture &role, const char *comment,
                           uint16_t sequence, int intervalCount)
{
    const std::array<uint16_t, 3> before = {TLM_SEQ, IGATE_TLM_SEQ, DIGI_TLM_SEQ};
    CHECK(role.tick() == std::string(role.prefix) + comment);
    CHECK(role.sequence == sequence);
    CHECK(role.intervalCount == intervalCount);
    for (size_t i = 0; i < std::size(roles); ++i)
        if (&roles[i].sequence != &role.sequence)
            CHECK(roles[i].sequence == before[i]);
}

static void expectRoleMetadata(const RoleFixture &role)
{
    const std::array<std::string, 3> messages = {
        std::string(role.metadataHeader) + "PARM.," + std::string(11, ',') + " ",
        std::string(role.metadataHeader) + "UNIT.," + std::string(11, ',') + " ",
        std::string(role.metadataHeader) + "EQNS.0,0,0,0,0,0,0,1,0,0,1,0,0,1,0 "
    };
    std::array<bool, 3> found{};
    unsigned count = 0;
    for (const auto &entry : slots)
    {
        if (!entry.Channel) continue;
        ++count;
        CHECK(entry.Channel == role.mask);
        CHECK(entry.length == strlen(entry.Info));
        auto it = std::find(messages.begin(), messages.end(), entry.Info);
        CHECK(it != messages.end());
        if (it == messages.end()) continue;
        size_t i = it - messages.begin();
        CHECK(!found[i]);
        found[i] = true;
        CHECK(entry.Delay == role.metadataDelay[i]);
    }
    CHECK(count == messages.size());
    CHECK(std::all_of(found.begin(), found.end(), [](bool value) { return value; }));
    CHECK(writeAttempts == 0 && rf1.empty() && rf2.empty() && internet.empty());
}

static void testRoleSequence(const RoleFixture &role)
{
    caseName = std::string(role.name) + " waits for interval";
    resetRoles();
    TLM_SEQ = 0;
    role.sequence = 7;
    expectRoleTick(role, "", 7, 1);
    expectRoleTick(role, "", 7, 2);
    expectRoleTick(role, "|!)!!{{|", 8, 0);
    CHECK(txIdle());
    finishCase();

    caseName = std::string(role.name) + " first report from retained zero";
    resetRoles();
    role.sequence = 0;
    expectRoleTick(role, "|!\"!!{{|", 1, 0);
    expectRoleMetadata(role);
    finishCase();

    caseName = std::string(role.name) + " Base91 rollover";
    resetRoles();
    role.sequence = 8278;
    role.intervalCount = 2;
    expectRoleTick(role, "|{z!!{{|", 8279, 0);
    expectRoleTick(role, "", 8279, 1);
    expectRoleTick(role, "", 8279, 2);
    expectRoleTick(role, "|!!!!{{|", 0, 0);
    CHECK(txIdle());
    expectRoleTick(role, "|!\"!!{{|", 1, 0);
    expectRoleMetadata(role);
    finishCase();

    caseName = std::string(role.name) + " metadata cadence at 100";
    resetRoles();
    role.sequence = 99;
    role.intervalCount = 2;
    expectRoleTick(role, "|\"*!!{{|", 100, 0);
    CHECK(txIdle());
    expectRoleTick(role, "", 100, 1);
    expectRoleTick(role, "", 100, 2);
    expectRoleTick(role, "|\"+!!{{|", 101, 0);
    expectRoleMetadata(role);
    finishCase();

    caseName = std::string(role.name) + " interval disabled";
    resetRoles();
    role.sequence = 0;
    role.intervalCount = 2;
    role.interval = 0;
    expectRoleTick(role, "", 0, 2);
    CHECK(txIdle());
    finishCase();

    caseName = std::string(role.name) + " no configured sensors";
    resetRoles();
    role.sequence = 0;
    memset(role.sensors, 0, sizeof(role.sensors));
    expectRoleTick(role, "", 0, 0);
    CHECK(txIdle());
    finishCase();

    caseName = std::string(role.name) + " sensor not visible";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    sen[1].visable = false;
    expectRoleTick(role, "", 8, 0);
    CHECK(txIdle());
    finishCase();
}

static void testRoleInteractions()
{
    caseName = "tracker smartbeacon exception";
    resetRoles();
    config.trk_smartbeacon = true;
    TLM_SEQ = 7;
    expectRoleTick(roles[0], "", 7, 1);
    tx_interval = config.trk_slowinterval;
    expectRoleTick(roles[0], "|!)!!{{|", 8, 0);
    config.trk_tlm_interval = 0;
    expectRoleTick(roles[0], "", 8, 0);
    CHECK(txIdle());
    finishCase();

    caseName = "all roles operating around tracker rollover";
    resetRoles();
    TLM_SEQ = 8279;
    IGATE_TLM_SEQ = 7;
    DIGI_TLM_SEQ = 8;
    trkTlmInvCount = 2;
    digiTlmInvCount = 1;
    expectRoleTick(roles[0], "|!!!!{{|", 0, 0);
    expectRoleTick(roles[1], "", 7, 1);
    expectRoleTick(roles[2], "", 8, 2);
    CHECK(txIdle());
    expectRoleTick(roles[0], "|!\"!!{{|", 1, 0);
    expectRoleTick(roles[1], "", 7, 2);
    expectRoleTick(roles[2], "|!*!!{{|", 9, 0);
    expectRoleMetadata(roles[0]);
    expectRoleTick(roles[0], "", 1, 1);
    expectRoleTick(roles[1], "|!)!!{{|", 8, 0);
    expectRoleTick(roles[2], "", 9, 1);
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
    testTlm0Sequence();
    for (const auto &role : roles)
        testRoleSequence(role);
    testRoleInteractions();
#ifdef RF2
    constexpr unsigned radios = 2;
#else
    constexpr unsigned radios = 1;
#endif
    printf("Telemetry slots=%d radios=%u passed=%u failed=%u\n", PKGTXSIZE, radios, passed, failed);
    return failed ? 1 : 0;
}
