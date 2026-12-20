// Host fixture for telemetry scheduler blocks and the actual TX queue consumer.
#include <algorithm>
#include <array>
#include <cassert>
#include <climits>
#include <mutex>
#include <limits>
#include <string>
#include <vector>
#include "aprs/telemetry_internal.h"
#include "aprs/telemetry_frame.h"
#include "aprs/path.h"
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
static unsigned fullWarnings, formatWarnings, writeAttempts;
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
    if (!strcmp(fmt, "TX queue full"))
        ++fullWarnings;
    else
    {
        assert(!strcmp(fmt, "Telemetry frame format failed"));
        ++formatWarnings;
    }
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
    fullWarnings = formatWarnings = writeAttempts = 0;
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

static void expectQueued(uint8_t mask, const Lines &expected, unsigned occupied = 0, uint32_t delay = 0)
{
    Lines actual;
    unsigned fillers = 0;
    for (const auto &entry : slots)
    {
        if (!entry.Channel) continue;
        CHECK(entry.length == strlen(entry.Info));
        if (entry.Info == filler)
        {
            ++fillers;
            CHECK(entry.Channel == INET_CHANNEL);
            CHECK(entry.Delay == 0);
            continue;
        }
        CHECK(entry.Delay == delay);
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

static fw::aprs::TelemetryAddress systemAddress()
{
    return {config.tlm0_mycall, config.tlm0_ssid, config.tlm0_path,
            fw::aprs::getPathView(config.tlm0_path), {}};
}

static void seedTlm0Sample()
{
    systemTLM.Sequence = 123;
    systemTLM.A1 = 1;
    systemTLM.A2 = 2;
    systemTLM.A3 = 3;
    systemTLM.A4 = 4;
    systemTLM.A5 = 5;
    systemTLM.BITS = 0x55;
}

static void expectRawSystemFrame(bool metadata, std::string_view body, const std::string &expected)
{
    char frame[sizeof(txQueueType::Info)];
    CHECK(fw::aprs::formatTelemetryFrame(systemAddress(), metadata, body, frame, sizeof(frame))
          == expected.size());
    CHECK(frame == expected);
}

static Lines tempMetadata(const std::string &prefix)
{
    return {
        prefix + "PARM.Temp,,,,,,,,,,,, ",
        prefix + "UNIT.Pkts,Pkts,Pkts,Pkts,Pkts,En,En,En,En,ON,ON,ON,ON ",
        prefix + "EQNS.0,1,0,0,1,0,0,1,0,0,1,0,0,1,0 ",
        prefix + "BITS.11111111,SYSTEM STATUS "
    };
}

static void setTempMetadata()
{
    memset(config.tlm0_PARM, 0, sizeof(config.tlm0_PARM));
    strcpy(config.tlm0_PARM[0], "Temp");
}

static void testHeader(uint8_t ssid, uint8_t path, const char *metadata, const char *data)
{
    caseName = "wire format ssid=" + std::to_string(ssid) + " path=" + std::to_string(path);
    reset(INET_CHANNEL);
    strcpy(config.tlm0_mycall, "HS5TQA");
    config.tlm0_ssid = ssid;
    config.tlm0_path = path;
    expectRawSystemFrame(true, "PARM.Temp", metadata);
    const std::string prefix(metadata, strstr(metadata, "PARM.Temp") - metadata);
    setTempMetadata();
    seedTlm0Sample();
    sendTelemetry_0_metadata();
    sendTelemetry_0_data();
    Lines expected = tempMetadata(prefix);
    expected.push_back(data);
    CHECK(writeAttempts == 0);
    expectQueued(INET_CHANNEL, expected);
    drain();
    expectDelivered(INET_CHANNEL, expected, 0);
    CHECK(writeAttempts == expected.size());
    finishCase();
}

static void testCB()
{
    for (const char *station : {"0TEST", "1TEST"})
    {
        caseName = std::string("CB UDP queue policy ") + station;
        reset(INET_CHANNEL);
        config.aprs_port = 14580;
        strcpy(config.tlm0_mycall, station);
        seedTlm0Sample();
        sendTelemetry_0_data();
        const std::string line = std::string(station) + "-1>APE32L:T#123,001,002,003,004,005,10101010";
        CHECK(writeAttempts == 0);
        expectQueued(INET_CHANNEL, {line});
        drain();
        CHECK(aprsUDP.output == "user APRSCB pass 9123\n" + line + "\r\n");
        CHECK(internet.empty() && writeAttempts == 0);

        aprsUDP = NetworkUDP{};
        aprsUDP.up = false;
        sendTelemetry_0_data();
        drain();
        CHECK(aprsUDP.output.empty() && internet.empty() && writeAttempts == 0);
        finishCase();
    }
}

struct HeaderRole
{
    const char *label;
    char (&source)[10];
    uint8_t &ssid;
    uint8_t &path;
    char *name;
    void (*send)(char *, int);
    int delay;
    bool &rf;
    bool &inet;
#ifdef RF2
    bool &rf2;
#endif
};

static const HeaderRole headerRoles[] = {
    {"tlm0", config.tlm0_mycall, config.tlm0_ssid, config.tlm0_path, nullptr,
     nullptr, 0, config.tlm0_2rf, config.tlm0_2inet,
#ifdef RF2
     config.tlm0_2rf2,
#endif
    },
    {"tracker", config.trk_mycall, config.trk_ssid, config.trk_path, config.trk_item,
     sendTelemetry_trk, 5000, config.trk_loc2rf, config.trk_loc2inet,
#ifdef RF2
     config.trk_loc2rf2,
#endif
    },
    {"igate", config.igate_mycall, config.igate_ssid, config.igate_path, config.igate_object,
     sendTelemetry_igate, 6000, config.igate_loc2rf, config.igate_loc2inet,
#ifdef RF2
     config.igate_loc2rf2,
#endif
    },
    {"digi", config.digi_mycall, config.digi_ssid, config.digi_path, nullptr,
     sendTelemetry_digi, 16000, config.digi_loc2rf, config.digi_loc2inet,
#ifdef RF2
     config.digi_loc2rf2,
#endif
    },
};

static constexpr uint8_t allChannels = RF_CHANNEL | INET_CHANNEL | RF2_CHANNEL;
#ifdef RF2
static constexpr uint8_t supportedChannels = allChannels;
#else
static constexpr uint8_t supportedChannels = RF_CHANNEL | INET_CHANNEL;
#endif
static const char longestPath[] = "TEST01-1,TEST02-1,TEST03-1,TEST04-1,TEST05-1,TEST06-1,TEST07-1,TEST08-1";
static_assert(sizeof(longestPath) == sizeof(config.path[0]));

static void resetHeaderRoles(uint8_t mask, unsigned occupied = 0, const HeaderRole *selected = nullptr)
{
    reset(0, occupied);
    for (const auto &role : headerRoles)
    {
        // Every routing flag of the other roles must disagree with the selected role.
        const uint8_t roleMask = !selected || selected == &role ? mask : mask ^ allChannels;
        role.rf = roleMask & RF_CHANNEL;
        role.inet = roleMask & INET_CHANNEL;
#ifdef RF2
        role.rf2 = roleMask & RF2_CHANNEL;
#endif
    }
    strcpy(config.path[0], longestPath);
    strcpy(config.path[1], "TEST1-1");
    strcpy(config.path[2], "TEST2-2");
    strcpy(config.path[3], "TEST3-3");
}

static void testHeaderRoles()
{
    struct Golden
    {
        const char *source;
        uint8_t ssid;
        uint8_t path;
        const char *name;
        const char *prefix;
        const char *stationAddressee;
        const char *namedAddressee;
    };
    const Golden golden[] = {
        {"0ABC", 0, 0, "ABC", "0ABC>APE32L:", "0ABC     ", "0ABC     "},
        {"HS5TQA", 1, 1, "AB C", "HS5TQA-1>APE32L-1:", "HS5TQA-1 ", "AB C     "},
        {"N0CALL", 15, 4, "AB CD EFG", "N0CALL-15>APE32L-4:", "N0CALL-15", "AB CD EFG"},
        {"N0CALL", 1, 5, "ABC", "N0CALL-1>APE32L,TRACE1-1:", "N0CALL-1 ", "N0CALL-1 "},
        {"SERVICE", 1, 13, "", "SERVICE-1>APE32L,TEST01-1,TEST02-1,TEST03-1,TEST04-1,TEST05-1,TEST06-1,TEST07-1,TEST08-1:", "SERVICE-1", "SERVICE-1"},
        {"1ABC", 15, 16, "AB C", "1ABC-15>APE32L,TEST3-3:", "1ABC-15  ", "AB C     "},
        {"N0SERVICE", 0, 255, "AB CD EFG", "N0SERVICE>APE32L,WIDE1-1:", "N0SERVICE", "AB CD EFG"},
    };
    char metadata[] = "PARM.Temp";
    char data[] = "T#123,001,002,003,004,005,10101010";
    for (const auto &item : golden)
    {
        for (const auto &role : headerRoles)
        {
            caseName = std::string(role.label) + " header path=" + std::to_string(item.path);
            resetHeaderRoles(allChannels, 0, &role);
            strcpy(role.source, item.source);
            role.ssid = item.ssid;
            role.path = item.path;
            if (role.name) strcpy(role.name, item.name);
            const std::string prefix(item.prefix);
            const char *addressee = role.name ? item.namedAddressee : item.stationAddressee;
            const std::string metadataPrefix = prefix + ":" + addressee + ":";
            Lines expected{metadataPrefix + "PARM.Temp "};
            if (role.send)
                role.send(metadata, role.delay);
            else
            {
                // A fixed-channel report always has all 13 label fields.
                expectRawSystemFrame(true, metadata, expected.front());
                setTempMetadata();
                seedTlm0Sample();
                sendTelemetry_0_metadata();
                sendTelemetry_0_data();
                expected = tempMetadata(metadataPrefix);
                expected.push_back(prefix + data);
            }
            expectQueued(supportedChannels, expected, 0, role.delay);
            CHECK(fullWarnings == 0 && formatWarnings == 0 && writeAttempts == 0);
            finishCase();
        }
    }
}

static void testHeaderLimits()
{
    const std::string prefix = "N0CALL-1>APE32L::N0CALL-1 :";
    const size_t bodySize = sizeof(txQueueType::Info) - 1 - prefix.size() - 1;
    for (const auto &role : headerRoles)
    {
        caseName = std::string(role.label) + " complete queue frame then overflow then short";
        resetHeaderRoles(allChannels, 0, &role);
        strcpy(role.source, "N0CALL");
        role.ssid = 1;
        role.path = 0;
        std::string body = "PARM." + std::string(bodySize - 5, 'A');
        const std::string exact = prefix + body + " ";
        if (!role.send)
        {
            expectRawSystemFrame(true, body, exact);
            CHECK(pkgTxPush(exact.data(), exact.size(), 0, supportedChannels));
            expectQueued(supportedChannels, {exact});
            char frame[sizeof(txQueueType::Info)];
            CHECK(fw::aprs::formatTelemetryFrame(systemAddress(), true, body + "B", frame, sizeof(frame)) == 0);
            CHECK(frame[0] == '\0');
            expectRawSystemFrame(true, "UNIT.V", prefix + "UNIT.V ");
            const std::string shortFrame = prefix + "UNIT.V ";
            CHECK(pkgTxPush(shortFrame.data(), shortFrame.size(), 0, supportedChannels));
            expectQueued(supportedChannels, {exact, shortFrame});
            finishCase();
            continue;
        }
        role.send(body.data(), role.delay);
        CHECK(exact.size() == sizeof(txQueueType::Info) - 1);
        expectQueued(supportedChannels, {exact}, 0, role.delay);
        body += "B";
        role.send(body.data(), role.delay);
        expectQueued(supportedChannels, {exact}, 0, role.delay);
        CHECK(formatWarnings == 1);
        char shortBody[] = "UNIT.V";
        role.send(shortBody, role.delay);
        expectQueued(supportedChannels, {exact, prefix + "UNIT.V "}, 0, role.delay);
        CHECK(fullWarnings == 0 && writeAttempts == 0 && status.dropCount == 7);
        finishCase();

        caseName = std::string(role.label) + " queue full and overflow";
        resetHeaderRoles(allChannels, PKGTXSIZE, &role);
        strcpy(role.source, "N0CALL");
        role.ssid = 1;
        role.path = 0;
        role.send(shortBody, role.delay);
        CHECK(fullWarnings == 1);
        role.send(body.data(), role.delay);
        CHECK(fullWarnings == 1 && formatWarnings == 1);
        expectQueued(supportedChannels, {}, PKGTXSIZE);
        CHECK(writeAttempts == 0 && status.dropCount == 7);
        finishCase();

        caseName = std::string(role.label) + " station name exceeds the addressee field";
        resetHeaderRoles(allChannels, 0, &role);
        strcpy(role.source, "SERVICE");
        role.ssid = 15;
        role.path = 0;
        role.send(shortBody, role.delay);
        expectQueued(supportedChannels, {});
        CHECK(formatWarnings == 1);
        finishCase();
    }

    caseName = "T# exact queue frame and overflow";
    resetHeaderRoles(allChannels, 0, &headerRoles[0]);
    const std::string dataPrefix = "N0CALL-1>APE32L:";
    std::string sample = "T#123," + std::string(sizeof(txQueueType::Info) - 1 - dataPrefix.size() - 6, '0');
    const std::string exact = dataPrefix + sample;
    CHECK(exact.size() == sizeof(txQueueType::Info) - 1);
    expectRawSystemFrame(false, sample, exact);
    CHECK(pkgTxPush(exact.data(), exact.size(), 0, supportedChannels));
    expectQueued(supportedChannels, {exact});
    sample += '0';
    char frame[sizeof(txQueueType::Info)];
    CHECK(fw::aprs::formatTelemetryFrame(systemAddress(), false, sample, frame, sizeof(frame)) == 0);
    CHECK(frame[0] == '\0');
    finishCase();
}

static void testHeaderMasks()
{
    char body[] = "PARM.Temp";
    const std::string expected = "N0CALL-1>APE32L-4::N0CALL-1 :PARM.Temp ";
    for (const auto &role : headerRoles)
    {
        for (uint8_t mask = 0; mask <= allChannels; ++mask)
        {
            caseName = std::string(role.label) + " metadata routes=" + std::to_string(mask);
            resetHeaderRoles(mask, 0, &role);
            strcpy(role.source, "N0CALL");
            role.ssid = 1;
            role.path = 4;
            const uint8_t supported = mask & supportedChannels;
            Lines lines{expected};
            if (role.send)
                role.send(body, role.delay);
            else
            {
                expectRawSystemFrame(true, body, expected);
                setTempMetadata();
                sendTelemetry_0_metadata();
                lines = tempMetadata("N0CALL-1>APE32L-4::N0CALL-1 :");
            }
            expectQueued(supported, supported ? lines : Lines{}, 0, role.delay);
            CHECK(fullWarnings == 0 && formatWarnings == 0 && writeAttempts == 0);
            finishCase();
        }
    }
}

static void testSystemAdapter()
{
    caseName = "TLM0 full configuration fields and queue order";
    resetHeaderRoles(allChannels, 0, &headerRoles[0]);
    strcpy(config.tlm0_mycall, "N0CALL");
    config.tlm0_ssid = 15;
    config.tlm0_path = 13;
    for (auto &field : config.tlm0_PARM)
        strcpy(field, "123456789");
    for (auto &field : config.tlm0_UNIT)
        strcpy(field, "1234567");
    config.tlm0_EQNS[0][0] = -1000.5f;
    config.tlm0_EQNS[0][1] = 0.010f;
    config.tlm0_EQNS[0][2] = -1000;
    strcpy(config.tlm0_comment, "123456789012345678901234");
    config.tlm0_BITS_Active = 0x01;
    config.digi_en = true;
    const std::string prefix = std::string("N0CALL-15>APE32L,") + longestPath + ":";
    const std::string header = prefix + ":N0CALL-15:";
    Lines expected{
        header + "PARM.123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789 ",
        header + "UNIT.1234567,1234567,1234567,1234567,1234567,1234567,1234567,1234567,1234567,1234567,1234567,1234567,1234567 ",
        header + "EQNS.-1000.500,0.010,-1000,0,1,0,0,1,0,0,1,0,0,1,0 ",
        header + "BITS.10000000,123456789012345678901234 ",
        prefix + "T#001,000,000,000,000,000,10110111"
    };
    tick();
    expectQueued(supportedChannels, expected);
    const auto first = std::find_if(std::begin(slots), std::end(slots),
        [&](const auto &entry) { return entry.Channel && entry.Info == expected.front(); });
    CHECK(first != std::end(slots));
    if (first != std::end(slots))
    {
        const size_t start = first - std::begin(slots);
        for (size_t i = 0; i < expected.size(); ++i)
            CHECK(slots[(start + i) % PKGTXSIZE].Info == expected[i]);
    }
    CHECK(formatWarnings == 0 && fullWarnings == 0);
    finishCase();

    caseName = "TLM0 short fields reuse buffer after long burst";
    drain();
    strcpy(config.tlm0_PARM[0], "");
    strcpy(config.tlm0_PARM[12], "");
    strcpy(config.tlm0_UNIT[3], "");
    expected[0] = header + "PARM.,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789, ";
    expected[1] = header + "UNIT.1234567,1234567,1234567,,1234567,1234567,1234567,1234567,1234567,1234567,1234567,1234567,1234567 ";
    expected.pop_back();
    sendTelemetry_0_metadata();
    expectQueued(supportedChannels, expected);
    CHECK(formatWarnings == 0 && fullWarnings == 0);
    finishCase();

    caseName = "TLM0 EQNS failure does not enqueue stale frame";
    drain();
    config.tlm0_EQNS[4][2] = std::numeric_limits<float>::quiet_NaN();
    expected.erase(expected.begin() + 2);
    sendTelemetry_0_metadata();
    expectQueued(supportedChannels, expected);
    CHECK(formatWarnings == 1 && fullWarnings == 0);
    finishCase();

    caseName = "TLM0 queue full and oversized EQNS";
    resetHeaderRoles(allChannels, PKGTXSIZE, &headerRoles[0]);
    for (auto &channel : config.tlm0_EQNS)
        for (auto &value : channel)
            value = std::numeric_limits<float>::max();
    sendTelemetry_0_metadata();
    expectQueued(supportedChannels, {}, PKGTXSIZE);
    CHECK(fullWarnings == 3 && formatWarnings == 1);
    finishCase();

    caseName = "TLM0 metadata addressee failure leaves data independent";
    resetHeaderRoles(allChannels, 0, &headerRoles[0]);
    strcpy(config.tlm0_mycall, "SERVICE");
    config.tlm0_ssid = 15;
    seedTlm0Sample();
    sendTelemetry_0_metadata();
    sendTelemetry_0_data();
    expectQueued(supportedChannels, {"SERVICE-15>APE32L:T#123,001,002,003,004,005,10101010"});
    CHECK(formatWarnings == 4 && fullWarnings == 0);
    finishCase();

    caseName = "TLM0 duplicate channel samples once in channel order";
    reset(INET_CHANNEL);
    systemTLM.ParmTimeout = nowMs + 3600000;
    config.tml0_data_channel[0] = 1;
    config.tml0_data_channel[1] = 1;
    config.tml0_data_channel[2] = 4;
    config.tml0_data_channel[3] = 4;
    config.tml0_data_channel[4] = 5;
    status.allCount = 300;
    status.digiCount = 12;
    status.dropCount = 10;
    tick();
    expectQueued(INET_CHANNEL, {"N0CALL-1>APE32L:T#001,255,000,012,000,003,10001000"});
    CHECK(statOld.allCount == 300 && statOld.digiCount == 12 && statOld.dropCount == 10);
    finishCase();
}

static void testPathLookup()
{
    caseName = "shared path mapping for existing String callers";
    resetHeaderRoles(0);
    const char *expected[] = {
        "", "DST1", "DST2", "DST3", "DST4", "TRACE1-1", "TRACE2-2", "TRACE3-3",
        "WIDE1-1", "RFONLY", "RELAY", "GATE", "ECHO", longestPath, "TEST1-1", "TEST2-2", "TEST3-3"
    };
    for (int i = 0; i < int(std::size(expected)); ++i)
    {
        CHECK(getPath(i) == expected[i]);
        CHECK(fw::aprs::getPathView(i) == expected[i]);
    }
    CHECK(getPath(-1) == "WIDE1-1");
    CHECK(getPath(17) == "WIDE1-1");
    CHECK(fw::aprs::getPathView(-1) == "WIDE1-1");
    CHECK(fw::aprs::getPathView(17) == "WIDE1-1");
    const String saved = getPath(13);
    config.path[0][0] = 0;
    CHECK(saved == longestPath);
    CHECK(getPath(13).empty());
    const fw::aprs::TelemetryAddress address{"N0CALL", 1, 13, fw::aprs::getPathView(13), {}};
    char header[40];
    const std::string expectedHeader = "N0CALL-1>APE32L,::N0CALL-1 :";
    CHECK(fw::aprs::formatTelemetryHeader(address, true, header, sizeof(header)) == expectedHeader.size());
    CHECK(header == expectedHeader);
    finishCase();
}

static void testFormatterBuffer()
{
    using fw::aprs::formatTelemetryFrame;
    using fw::aprs::formatTelemetryHeader;
    const fw::aprs::TelemetryAddress address{"N0CALL", 1, 5, "TRACE1-1", "AB C"};
    const std::string header = "N0CALL-1>APE32L,TRACE1-1::AB C     :";
    const std::string first = "PARM." + std::string(100, 'A');
    const std::string second = "UNIT.V";
    const std::string expected = header + second + " ";
    std::array<char, sizeof(txQueueType::Info) + 2> storage;
    char *out = storage.data() + 1;
    constexpr size_t capacity = sizeof(txQueueType::Info);
    constexpr char canary = 'X';
    caseName = "metadata formatter reuses caller buffer";
    storage.fill(canary);
    CHECK(formatTelemetryFrame(address, true, first, out, capacity) == header.size() + first.size() + 1);
    CHECK(out == header + first + " ");
    CHECK(formatTelemetryFrame(address, true, second, out, capacity) == expected.size());
    CHECK(out == expected);
    CHECK(formatTelemetryFrame(address, true, second, out, expected.size()) == 0);
    CHECK(out[0] == '\0');
    CHECK(formatTelemetryFrame(address, true, second, out, capacity) == expected.size());
    CHECK(out == expected);
    CHECK(storage.front() == canary && storage.back() == canary);
    finishCase();

    for (bool metadata : {false, true})
    {
        const std::string expectedHeader = metadata ? header : "N0CALL-1>APE32L,TRACE1-1:";
        const std::string line = expectedHeader + second + (metadata ? " " : "");
        caseName = metadata ? "metadata exact header capacity" : "data exact header capacity";
        for (size_t cap : {size_t(0), size_t(1), expectedHeader.size(), expectedHeader.size() + 1})
        {
            storage.fill(canary);
            const size_t length = formatTelemetryHeader(address, metadata, out, cap);
            if (cap > expectedHeader.size())
            {
                CHECK(length == expectedHeader.size());
                CHECK(out == expectedHeader);
            }
            else
            {
                CHECK(length == 0);
                if (cap) CHECK(out[0] == '\0');
            }
            CHECK(storage.front() == canary && out[cap] == canary);
        }
        finishCase();

        caseName = metadata ? "metadata exact frame capacity" : "data exact frame capacity";
        for (size_t cap : {size_t(0), size_t(1), line.size(), line.size() + 1})
        {
            storage.fill(canary);
            const size_t length = formatTelemetryFrame(address, metadata, second, out, cap);
            if (cap > line.size())
            {
                CHECK(length == line.size());
                CHECK(out == line);
            }
            else
            {
                CHECK(length == 0);
                if (cap) CHECK(out[0] == '\0');
            }
            CHECK(storage.front() == canary && out[cap] == canary);
        }
        finishCase();
    }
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
    uint8_t (&precision)[5];
    float (&offset)[5];
    bool (&average)[5];
    String (*tick)();
    const char *metadataHeader;
    uint8_t mask;
    std::array<uint32_t, 3> metadataDelay;
};

static const RoleFixture roles[] = {
    {"tracker", "", TLM_SEQ, trkTlmInvCount, config.trk_tlm_interval,
     config.trk_tlm_sensor, config.trk_tlm_precision, config.trk_tlm_offset, config.trk_tlm_avg,
     tickTracker, "N0TRK>APE32L::N0TRK    :", RF_CHANNEL, {5000, 10000, 15000}},
    {"igate", "POS", IGATE_TLM_SEQ, igateTlmInvCount, config.igate_tlm_interval,
     config.igate_tlm_sensor, config.igate_tlm_precision, config.igate_tlm_offset, config.igate_tlm_avg,
     tickIGate, "N0IG>APE32L::N0IG     :", INET_CHANNEL, {3000, 6000, 9000}},
    {"digi", "POS", DIGI_TLM_SEQ, digiTlmInvCount, config.digi_tlm_interval,
     config.digi_tlm_sensor, config.digi_tlm_precision, config.digi_tlm_offset, config.digi_tlm_avg,
     tickDigi, "N0DIG>APE32L::N0DIG    :", RF_CHANNEL | INET_CHANNEL, {6000, 11000, 16000}},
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

static void testRolePairs(const RoleFixture &role)
{
    const uint8_t selectors[] = {1, 2, 3, 4, SENSOR_NUMBER};
    const double samples[] = {0, 90, 91, 8280, 1472};
    const char *pairs[] = {"!!", "!{", "\"!", "{{", "11"};
    for (unsigned mask = 0; mask < 32; ++mask)
    {
        caseName = std::string(role.name) + " enabled channels mask=" + std::to_string(mask);
        resetRoles();
        role.sequence = 7;
        role.intervalCount = 2;
        std::string expected = "|!)";
        for (size_t i = 0; i < 5; ++i)
        {
            role.sensors[i] = (mask & (1u << i)) ? selectors[i] : 0;
            sen[selectors[i] - 1].visable = true;
            sen[selectors[i] - 1].sample = samples[i];
            sen[selectors[i] - 1].average = 753;
            role.average[i] = true;
            if (role.sensors[i]) expected += pairs[i];
        }
        expected += '|';
        expectRoleTick(role, mask ? expected.c_str() : "", mask ? 8 : 7, 0);
        CHECK(txIdle());
        finishCase();
    }

    caseName = std::string(role.name) + " repeated sensor with slot-specific precision and offset";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    for (size_t i = 0; i < 5; ++i)
    {
        role.sensors[i] = 1;
        role.precision[i] = i + 1;
        role.offset[i] = -0.5f;
    }
    sen[0].sample = 0.625;
    expectRoleTick(role, "|!)!\"!-\"C.d{{|", 8, 0);
    CHECK(txIdle());
    finishCase();

    caseName = std::string(role.name) + " high light sample with precision five";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    sen[0].sample = 0;
    role.offset[0] = -1.5f;
    sen[1].sample = 50000;
    role.precision[1] = 5;
    expectRoleTick(role, "|!)!!{{|", 8, 0);
    CHECK(txIdle());
    finishCase();

    caseName = std::string(role.name) + " missing sample after sensor read failure";
    resetRoles();
    role.sequence = 100;
    role.intervalCount = 2;
    sen[1].sample = std::numeric_limits<double>::quiet_NaN();
    expectRoleTick(role, "", 101, 0);
    expectRoleMetadata(role);
    finishCase();

    for (uint8_t invalid : {uint8_t(SENSOR_NUMBER + 1), uint8_t(255)})
    {
        caseName = std::string(role.name) + " invalid sensor ID";
        resetRoles();
        role.sequence = 100;
        role.intervalCount = 2;
        role.sensors[1] = invalid;
        expectRoleTick(role, "", 101, 0);
        expectRoleMetadata(role);
        finishCase();
    }

    caseName = std::string(role.name) + " non-finite offset";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    role.offset[1] = std::numeric_limits<float>::infinity();
    expectRoleTick(role, "", 8, 0);
    CHECK(txIdle());
    finishCase();

    caseName = std::string(role.name) + " append failure and next report";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    String::failConcat = true;
    expectRoleTick(role, "", 8, 0);
    String::failConcat = false;
    role.intervalCount = 2;
    role.sensors[1] = 0;
    expectRoleTick(role, "|!*!!|", 9, 0);
    CHECK(txIdle());
    finishCase();
}

void testSystemFormatter();
void testBase91Encoder();

int main()
{
    caseName = "TLM0 bounded formatter";
    testSystemFormatter();
    finishCase();
    caseName = "Base91 bounded encoder and decoder";
    testBase91Encoder();
    finishCase();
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
    testHeaderRoles();
    testHeaderLimits();
    testHeaderMasks();
    testSystemAdapter();
    testPathLookup();
    testFormatterBuffer();
    testTlm0Sequence();
    for (const auto &role : roles)
        testRoleSequence(role);
    testRoleInteractions();
    for (const auto &role : roles)
        testRolePairs(role);
#ifdef RF2
    constexpr unsigned radios = 2;
#else
    constexpr unsigned radios = 1;
#endif
    printf("Telemetry slots=%d radios=%u passed=%u failed=%u\n", PKGTXSIZE, radios, passed, failed);
    return failed ? 1 : 0;
}
