// Host fixture for telemetry scheduler blocks and the actual TX queue consumer.
#include <algorithm>
#include <array>
#include <cassert>
#include <climits>
#include <mutex>
#include <thread>
#include <limits>
#include <string>
#include <vector>
#include "../../src/config/factory_intervals.h"
#include "../../src/config/board_defaults.h"
#include "millis_timer.h"
#include "aprs/telemetry.h"
#include "aprs/telemetry_internal.h"
#include "aprs/telemetry_frame.h"
#include "aprs/path.h"
#include "aprs/encoding.h"
#include "aprs/task.h"
#include "aprs/tx_internal.h"
#include "app/statistics.h"
#include "app/power_activity.h"
#include "board/power_state.h"
#include "board/battery_state.h"
#include "board/tsens.h"
#include "network/aprs_is.h"
#include "NetworkUdp.h"
#include "LibAPRSesp.h"
#include "config_persistence.h"
#include "radio/setup.h"
#include "sensors/snapshot.h"

using Lines = std::vector<std::string>;
using fw::settings::setText;
static uint32_t nowMs = 3000;
Configuration config;
statusType status{};
RetainedCounts statOld{};
dataTLMType systemTLM;
uint16_t TLM_SEQ, IGATE_TLM_SEQ, DIGI_TLM_SEQ;
uint16_t tx_interval;
int trkTlmInvCount, igateTlmInvCount, digiTlmInvCount;
static fw::sensor::SensorSnapshot publication{};
static bool settingsAvailable = true;
static bool settingsHeld = false;
static bool settingsBusy = false;
static uint32_t requestedVersion = 5;
static unsigned settingsReads, versionReads, snapshotCopies;
static uint32_t copiedVersion;
static bool snapshotBusy = false;
static void (*afterSettingsRead)() = nullptr;
static void (*afterSnapshotCopy)() = nullptr;

namespace fw::settings {
Edit::Edit(bool wait)
{
    assert(!wait);
    ++settingsReads;
    locked_ = settingsAvailable && !settingsBusy && !settingsHeld;
    if (locked_)
        settingsHeld = true;
}
Edit::~Edit() { unlock(); }
void Edit::unlock()
{
    if (locked_)
    {
        assert(settingsHeld);
        settingsHeld = false;
        locked_ = false;
        if (afterSettingsRead)
        {
            const auto callback = afterSettingsRead;
            afterSettingsRead = nullptr;
            callback();
        }
    }
}
bool editsAvailable() { return settingsAvailable; }
} // namespace fw::settings
fw::radio::SameSettings::SameSettings(uint8_t) : same_(read_) {}
bool fw::radio::setupHeld(uint8_t) { return false; }

uint32_t fw::sensor::requestedInputsVersion()
{
    assert(settingsHeld || !settingsAvailable);
    ++versionReads;
    return settingsAvailable ? requestedVersion : 1;
}

fw::data::ReadStatus fw::sensor::copyCurrent(SampleSnapshot &out, uint32_t expectedInputsVersion)
{
    assert(!settingsHeld);
    ++snapshotCopies;
    copiedVersion = expectedInputsVersion;
    using fw::data::ReadStatus;
    if (snapshotBusy)
        return ReadStatus::Busy;
    if (!publication.revision)
        return ReadStatus::Empty;
    if (!expectedInputsVersion || publication.value.inputsVersion != expectedInputsVersion)
        return ReadStatus::ConfigChanged;
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
        out.value.sample[row] = publication.value.rows[row].sample;
    out.value.inputsVersion = publication.value.inputsVersion;
    out.value.visible = publication.value.current(nowMs);
    out.revision = publication.revision;
    out.publishedMs = publication.publishedMs;
    if (afterSnapshotCopy)
    {
        const auto callback = afterSnapshotCopy;
        afterSnapshotCopy = nullptr;
        callback();
    }
    return ReadStatus::Ok;
}

static void setVisible(unsigned row)
{
    publication.value.visible |= uint16_t{1} << row;
}
std::atomic<uint8_t> Sleep_Activate;
std::atomic<uint32_t> timeSleep{0};
std::atomic<bool> radioPollStarted{true};
float VBat, TempNTC;
bool VBat_Flag;
std::atomic<bool> ax25_stateTx{false};
static bool rf2Busy;
static txQueueType slots[PKGTXSIZE];

static Socket socketMock;
extern NetworkUDP aprsUDP;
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

void checkTelemetryLocksReleased() { assert(!settingsHeld); }
uint32_t millis() { checkTelemetryLocksReleased(); return nowMs; }
static float chipTemperature = 0;
static bool temperatureAvailable = true;
static unsigned temperatureReads = 0;

bool fw::board::readChipTemperature(float &celsius, TemperatureUse use)
{
    assert(use == TemperatureUse::Telemetry);
    ++temperatureReads;
    if (!temperatureAvailable)
        return false;
    celsius = chipTemperature;
    return true;
}
void warn(const char *fmt, ...)
{
    checkTelemetryLocksReleased();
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

bool APRS_radioResting() { return false; }
volatile bool systemRebootPending = false;
std::atomic<bool> radiosHeld{false};
fw::radio::RadioStatus APRS_radioStatus(uint8_t) { return {fw::radio::LinkState::Listening, false, 0}; }
bool APRS_txUnderWay(uint8_t channel) { return channel == 1 ? ax25_stateTx.load() : rf2Busy; }
void APRS_sendTNC2Pkt(uint8_t *data, size_t len, uint32_t)
{
    assert(!ax25_stateTx);
    record(RF_CHANNEL, rf1, reinterpret_cast<const char *>(data), len);
    ax25_stateTx = true;
}

#ifdef RF2
bool APRS_rf2TxBusy() { return rf2Busy; }
void APRS_sendTNC2Pkt2(uint8_t *data, size_t len, uint32_t)
{
    assert(!rf2Busy);
    record(RF2_CHANNEL, rf2, reinterpret_cast<const char *>(data), len);
    rf2Busy = true;
}
#endif

// The two schedules of taskAPRS for the system telemetry.
static MillisTimer telemetryNamesTimer, telemetryTimer;
// Milliseconds until the timer is due.
static uint32_t left(const MillisTimer &timer)
{
    uint32_t low = 0, high = 1u << 31;
    while (low < high)
    {
        const uint32_t middle = low + (high - low) / 2;
        if (timer.due(nowMs + middle))
            high = middle;
        else
            low = middle + 1;
    }
    return low;
}

static void tick()
{
#include "tick.inc"
}

#include "position_schedule.inc"

// The start of each pass of taskAPRS.
static std::atomic<uint8_t> reportRequests{0};
void reportAgain(uint8_t reports) { reportRequests |= reports; }
static MillisTimer tickTimer, trackerStatusTimer, igateTimer, igateStatusTimer, digiTimer, digiStatusTimer, weatherTimer;
static std::atomic<bool> igateBeaconRequest{false};
static unsigned int tx_counter;
static void takeReports()
{
#include "again.inc"
}

// These blocks run only after a role has a position report to send.
static String tickTracker()
{
    char text[fw::aprs::telemetryBase91Capacity];
    fw::aprs::LineWriter extra(text, sizeof(text));
#include "trk_tick.inc"
    return text;
}

static String tickIGate()
{
    char text[fw::aprs::telemetryBase91Capacity];
    fw::aprs::LineWriter telemetry(text, sizeof(text));
#include "igate_tick.inc"
    return std::string("POS") + text;
}

static String tickDigi()
{
    char text[fw::aprs::telemetryBase91Capacity];
    fw::aprs::LineWriter telemetry(text, sizeof(text));
#include "digi_tick.inc"
    return std::string("POS") + text;
}

namespace factory = fw::settings::factory; // For the lines out of defaults.cpp.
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
    config.rf1.en = true;
    config.rf1.mode = RF_MODE_LoRa;
#endif
    config.igate_en = config.rf.en = true;
    config.rf.mode = RF_MODE_LoRa;
    config.aprs_port = 24580;
    config.tx_timeslot = 100;

    systemTLM = {};
    telemetryNamesTimer = telemetryTimer = MillisTimer(); // Due at once.
    statOld = {};
    status.allCount = status.rf2inet = status.inet2rf = status.digiCount = status.dropCount = 0;
    status.dropCount = statOld.dropCount = 7;
    Sleep_Activate = ACTIVATE_TELEMETRY;
    fw::power::setStandbyDeadline(0);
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
    CHECK(nowMs == before && left(telemetryNamesTimer) == 3600000);
    CHECK(left(telemetryTimer) == 600000);
    CHECK(fw::power::standbyDeadline() == before + 5000 && !(Sleep_Activate & ACTIVATE_TELEMETRY));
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
    config.igate_en = config.rf.en = false;
#ifdef RF2
    config.rf1.en = false;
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
    void (*send)(const fw::aprs::PositionTelemetryChannels &);
    std::array<uint32_t, 3> delays;
    char (*parm)[5][10];
    char (*unit)[5][8];
    float (*eqns)[5][3];
    bool &rf;
    bool &inet;
#ifdef RF2
    bool &rf2;
#endif
};

static const HeaderRole headerRoles[] = {
    {"tlm0", config.tlm0_mycall, config.tlm0_ssid, config.tlm0_path, nullptr,
     nullptr, {}, nullptr, nullptr, nullptr, config.tlm0_2rf, config.tlm0_2inet,
#ifdef RF2
     config.tlm0_2rf2,
#endif
    },
    {"tracker", config.trk_mycall, config.trk_ssid, config.trk_path, config.trk_item,
     sendTelemetry_trk_metadata, {5000, 10000, 15000}, &config.trk_tlm_PARM, &config.trk_tlm_UNIT,
     &config.trk_tlm_EQNS, config.trk_loc2rf, config.trk_loc2inet,
#ifdef RF2
     config.trk_loc2rf2,
#endif
    },
    {"igate", config.igate_mycall, config.igate_ssid, config.igate_path, config.igate_object,
     sendTelemetry_igate_metadata, {3000, 6000, 9000}, &config.igate_tlm_PARM, &config.igate_tlm_UNIT,
     &config.igate_tlm_EQNS, config.igate_loc2rf, config.igate_loc2inet,
#ifdef RF2
     config.igate_loc2rf2,
#endif
    },
    {"digi", config.digi_mycall, config.digi_ssid, config.digi_path, nullptr,
     sendTelemetry_digi_metadata, {6000, 11000, 16000}, &config.digi_tlm_PARM, &config.digi_tlm_UNIT,
     &config.digi_tlm_EQNS, config.digi_loc2rf, config.digi_loc2inet,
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

static fw::aprs::PositionTelemetryChannels headerChannels(unsigned count)
{
    uint8_t sensors[5]{};
    for (unsigned i = 0; i < count; ++i)
        sensors[i] = i + 1;
    return fw::aprs::selectPositionTelemetryChannels(sensors);
}

static Lines positionMetadata(const std::string &prefix)
{
    return {prefix + "PARM.Temp,,,,,,,,,,,, ",
            prefix + "UNIT.V,,,,,,,,,,,, ",
            prefix + "EQNS.0,1,0,0,1,0,0,1,0,0,1,0,0,1,0 "};
}

static void seedPositionMetadata(const HeaderRole &role)
{
    strcpy((*role.parm)[0], "Temp");
    strcpy((*role.unit)[0], "V");
    for (auto &row : *role.eqns)
        row[1] = 1;
}

static void expectPositionMetadata(uint8_t mask, const Lines &expected,
                                   const std::array<uint32_t, 3> &delays,
                                   unsigned occupied = 0)
{
    unsigned fillers = 0;
    std::vector<bool> found(expected.size());
    for (const auto &entry : slots)
    {
        if (!entry.Channel) continue;
        CHECK(entry.length == strlen(entry.Info));
        if (entry.Info == filler)
        {
            ++fillers;
            CHECK(entry.Channel == INET_CHANNEL && entry.Delay == 0);
            continue;
        }
        CHECK(entry.Channel == mask);
        const auto it = std::find(expected.begin(), expected.end(), entry.Info);
        CHECK(it != expected.end());
        if (it == expected.end()) continue;
        const size_t i = it - expected.begin();
        CHECK(!found[i]);
        found[i] = true;
        CHECK(entry.Delay == delays[i]);
        CHECK(entry.timeStamp == nowMs);
    }
    CHECK(fillers == occupied);
    CHECK(std::all_of(found.begin(), found.end(), [](bool value) { return value; }));

    if (!expected.empty())
    {
        const auto first = std::find_if(std::begin(slots), std::end(slots),
            [&](const auto &entry) { return entry.Channel && entry.Info == expected.front(); });
        CHECK(first != std::end(slots));
        if (first != std::end(slots))
        {
            const size_t start = first - std::begin(slots);
            for (size_t i = 0; i < expected.size(); ++i)
                CHECK(slots[(start + i) % PKGTXSIZE].Info == expected[i]);
        }
    }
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
        bool timestamp = false;
    };
    const Golden golden[] = {
        {"0ABC", 0, 0, "ABC", "0ABC>APE32L:", "0ABC     ", "ABC      "},
        {"N0CALL", 1, 0, "AB", "N0CALL-1>APE32L:", "N0CALL-1 ", "N0CALL-1 "},
        {"N0CALL", 1, 0, "A!_", "N0CALL-1>APE32L:", "N0CALL-1 ", "A--      "},
        {"N0CALL", 1, 0, "A!_", "N0CALL-1>APE32L:", "N0CALL-1 ", "A!_      ", true},
        {"HS5TQA", 1, 1, "AB C", "HS5TQA-1>APE32L-1:", "HS5TQA-1 ", "AB C     "},
        {"N0CALL", 15, 4, "AB CD EFG", "N0CALL-15>APE32L-4:", "N0CALL-15", "AB CD EFG"},
        {"N0CALL", 1, 5, "ABC", "N0CALL-1>APE32L,TRACE1-1:", "N0CALL-1 ", "ABC      ", true},
        {"SERVICE", 1, 13, "", "SERVICE-1>APE32L,TEST01-1,TEST02-1,TEST03-1,TEST04-1,TEST05-1,TEST06-1,TEST07-1,TEST08-1:", "SERVICE-1", "SERVICE-1"},
        {"1ABC", 15, 16, "AB C", "1ABC-15>APE32L,TEST3-3:", "1ABC-15  ", "AB C     "},
        {"N0SERVICE", 0, 255, "AB CD EFG", "N0SERVICE>APE32L,WIDE1-1:", "N0SERVICE", "AB CD EFG"},
    };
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
            if (role.name)
            {
                strcpy(role.name, item.name);
                // The other role uses the opposite form of the name.
                config.trk_timestamp = role.name == config.trk_item ? item.timestamp : !item.timestamp;
                config.igate_timestamp = !config.trk_timestamp;
            }
            const std::string prefix(item.prefix);
            const char *addressee = role.name ? item.namedAddressee : item.stationAddressee;
            const std::string metadataPrefix = prefix + ":" + addressee + ":";
            if (role.send)
            {
                seedPositionMetadata(role);
                role.send(headerChannels(1));
                expectPositionMetadata(supportedChannels, positionMetadata(metadataPrefix), role.delays);
            }
            else
            {
                setTempMetadata();
                seedTlm0Sample();
                sendTelemetry_0_metadata();
                sendTelemetry_0_data();
                auto expected = tempMetadata(metadataPrefix);
                expected.push_back(prefix + data);
                expectQueued(supportedChannels, expected);
            }
            CHECK(fullWarnings == 0 && formatWarnings == 0 && writeAttempts == 0);
            finishCase();
        }
    }
}

static void checkExactEqns(const fw::aprs::TelemetryAddress &address, const float (&coefficients)[5][3],
                           const fw::aprs::PositionTelemetryChannels *channels,
                           const std::string &expected)
{
    std::array<char, sizeof(txQueueType::Info) + 2> storage;
    char *out = storage.data() + 1;
    for (size_t cap : {size_t(0), size_t(1), expected.size(), expected.size() + 1})
    {
        storage.fill('X');
        const size_t length = fw::aprs::formatTelemetryEqns(address, coefficients, out, cap, channels);
        if (cap > expected.size())
        {
            CHECK(length == expected.size() && out == expected);
        }
        else
        {
            CHECK(length == 0);
            if (cap) CHECK(out[0] == '\0');
        }
        CHECK(storage.front() == 'X' && out[cap] == 'X');
    }
}

bool telemetryEqnsRoundtrip(const char *eqns, const float (&expectedEqns)[5][3]);

static void testPrecisionRoles()
{
    struct Sample
    {
        float coefficients[5][3];
        const char *wire;
        bool longPath;
        const float (*decoded)[5][3] = nullptr;
    };
    float canonicalReload[5][3];
    Sample reload{{}, "EQNS.-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123,-10.123 ",
                  true, &canonicalReload};
    for (size_t i = 0; i < 5; ++i)
        for (size_t j = 0; j < 3; ++j)
        {
            reload.coefficients[i][j] = -10.12299919f;
            canonicalReload[i][j] = -10.123f;
        }
    assert(reload.coefficients[0][0] != canonicalReload[0][0]);
    const Sample samples[] = {
        {{{0.0001f, 0.00001f, -0.0001f}, {-0.00001f, 0.0005f, -0.0005f},
          {0.0004f, -0.0004f, 0.010f}, {1000.123f, -1000.123f, 9999},
          {-9999, 0, 1}},
         "EQNS.0.0001,0.00001,-0.0001,-0.00001,0.0005,-0.0005,0.0004,-0.0004,0.010,1000.123,-1000.123,9999,-9999,0,1 ", false},
        {{{-99.12345f, -98.23456f, -97.34567f}, {-96.45678f, -95.56789f, -94.67891f},
          {-93.78912f, -92.89123f, -91.91234f}, {-90.12345f, -89.23456f, -88.34567f},
          {-87.45678f, -86.56789f, -85.67891f}},
         "EQNS.-99.12345,-98.23456,-97.34567,-96.45678,-95.56789,-94.67891,-93.78912,-92.89123,-91.91234,-90.12345,-89.23456,-88.34567,-87.45678,-86.56789,-85.67891 ", true},
        reload,
    };
    for (const auto &sample : samples)
    {
        for (const auto &role : headerRoles)
        {
            caseName = std::string(role.label) + (sample.decoded ? " reloaded EQNS long path" :
                sample.longPath ? " dense EQNS long path" : " EQNS precision");
            const std::string header = std::string("N0QBFZ-15>APE32L") +
                (sample.longPath ? std::string(",") + longestPath : "") + "::N0QBFZ-15:";
            const size_t expectedLength = header.size() + strlen(sample.wire);
            const uint8_t mask = expectedLength > 252 ? INET_CHANNEL : supportedChannels;
            resetHeaderRoles(mask, 0, &role);
            strcpy(role.source, "N0QBFZ");
            role.ssid = 15;
            role.path = sample.longPath ? 13 : 0;
            const fw::aprs::TelemetryAddress address{role.source, role.ssid, role.path,
                fw::aprs::getPathView(role.path), {}};
            const auto channels = headerChannels(5);
            Lines expected;
            if (role.send)
            {
                seedPositionMetadata(role);
                memcpy(*role.eqns, sample.coefficients, sizeof(sample.coefficients));
                role.send(channels);
                expected = positionMetadata(header);
                expected[2] = header + sample.wire;
                expectPositionMetadata(mask, expected, role.delays);
            }
            else
            {
                setTempMetadata();
                memcpy(config.tlm0_EQNS, sample.coefficients, sizeof(sample.coefficients));
                sendTelemetry_0_metadata();
                expected = tempMetadata(header);
                expected[2] = header + sample.wire;
                expectQueued(mask, expected);
            }
            checkExactEqns(address, sample.coefficients, role.send ? &channels : nullptr, expected[2]);
            bool foundEqns = false;
            for (const auto &entry : slots)
            {
                if (entry.Channel && strstr(entry.Info, ":EQNS."))
                {
                    CHECK(!foundEqns);
                    foundEqns = true;
                    CHECK(entry.length == expectedLength);
                    CHECK(telemetryEqnsRoundtrip(entry.Info, sample.decoded ? *sample.decoded : sample.coefficients));
                }
            }
            CHECK(foundEqns);
            CHECK(expected[2].size() < sizeof(txQueueType::Info));
            CHECK(expected[2].size() - expected[2].find(':') - 1 <= 255);
            if (sample.longPath)
                CHECK(expectedLength == (sample.decoded ? 225 : 255));
            CHECK(formatWarnings == 0 && fullWarnings == 0 && writeAttempts == 0);
            scan(17000);
            drain();
            expectDelivered(mask, expected, 0);
            finishCase();
        }
    }
}

static void testHeaderLimits()
{
    const std::string prefix = std::string("N0CALL-1>APE32L,") + longestPath + "::N0CALL-1 :";
    std::string eqns = prefix + "EQNS.";
    for (unsigned i = 0; i < 15; ++i)
    {
        if (i) eqns += ',';
        eqns += "-9998.125";
    }
    eqns += ' ';
    caseName = "TLM0 exact EQNS formatter capacity";
    resetHeaderRoles(allChannels, 0, &headerRoles[0]);
    strcpy(config.tlm0_mycall, "N0CALL");
    config.tlm0_ssid = 1;
    config.tlm0_path = 13;
    for (auto &row : config.tlm0_EQNS)
        for (auto &value : row)
            value = -9998.125f;
    checkExactEqns(systemAddress(), config.tlm0_EQNS, nullptr, eqns);
    char frame[sizeof(txQueueType::Info)];
    const size_t length = fw::aprs::formatTelemetryEqns(systemAddress(), config.tlm0_EQNS, frame, sizeof(frame));
    CHECK(length == eqns.size() && frame == eqns);
    CHECK(pkgTxPush(frame, length, 0, supportedChannels));
    expectQueued(supportedChannels, {eqns});
    finishCase();

    for (const auto &role : headerRoles)
    {
        if (!role.send) continue;
        caseName = std::string(role.label) + " exact formatter capacity, complete queue frame and recovery";
        resetHeaderRoles(allChannels, 0, &role);
        strcpy(role.source, "N0CALL");
        role.ssid = 1;
        role.path = 13;
        for (auto &field : *role.parm)
            strcpy(field, "123456789");
        for (auto &field : *role.unit)
            strcpy(field, "1234567");
        for (auto &row : *role.eqns)
            for (auto &value : row)
                value = -9998.125f;
        auto expected = positionMetadata(prefix);
        expected[0] = prefix + "PARM.123456789,123456789,123456789,123456789,123456789,,,,,,,, ";
        expected[1] = prefix + "UNIT.1234567,1234567,1234567,1234567,1234567,,,,,,,, ";
        expected[2] = eqns;
        const auto channels = headerChannels(5);
        checkExactEqns({role.source, role.ssid, role.path, fw::aprs::getPathView(role.path), {}},
                       *role.eqns, &channels, eqns);
        role.send(channels);
        expectPositionMetadata(supportedChannels, expected, role.delays);
        CHECK(formatWarnings == 0 && fullWarnings == 0);
        memset(slots, 0, sizeof(slots));
        (*role.eqns)[4][2] = std::numeric_limits<float>::quiet_NaN();
        role.send(headerChannels(5));
        expected.pop_back();
        expectPositionMetadata(supportedChannels, expected, role.delays);
        CHECK(formatWarnings == 1 && fullWarnings == 0);
        memset(slots, 0, sizeof(slots));
        strcpy((*role.parm)[0], "");
        strcpy((*role.unit)[0], "");
        (*role.eqns)[0][0] = 0;
        (*role.eqns)[0][1] = 1;
        (*role.eqns)[0][2] = 0;
        role.send(headerChannels(1));
        expected = positionMetadata(prefix);
        expected[0] = prefix + "PARM." + std::string(12, ',') + " ";
        expected[1] = prefix + "UNIT." + std::string(12, ',') + " ";
        expectPositionMetadata(supportedChannels, expected, role.delays);
        CHECK(formatWarnings == 1 && fullWarnings == 0 && writeAttempts == 0);
        finishCase();

        for (unsigned occupied : {unsigned(PKGTXSIZE - 2), unsigned(PKGTXSIZE)})
        {
            caseName = std::string(role.label) + " partial/full queue " + std::to_string(occupied);
            resetHeaderRoles(allChannels, occupied, &role);
            strcpy(role.source, "N0CALL");
            role.ssid = 1;
            role.path = 13;
            seedPositionMetadata(role);
            role.send(headerChannels(1));
            expected = positionMetadata(prefix);
            expected.resize(PKGTXSIZE - occupied);
            expectPositionMetadata(supportedChannels, expected, role.delays, occupied);
            CHECK(fullWarnings == 3 - expected.size() && formatWarnings == 0);
            CHECK(writeAttempts == 0 && status.dropCount == 7);
            finishCase();

            caseName = std::string(role.label) + " full/partial queue and invalid EQNS";
            resetHeaderRoles(allChannels, occupied, &role);
            strcpy(role.source, "N0CALL");
            role.ssid = 1;
            role.path = 13;
            seedPositionMetadata(role);
            (*role.eqns)[4][2] = std::numeric_limits<float>::quiet_NaN();
            role.send(headerChannels(5));
            expected = positionMetadata(prefix);
            expected.resize(PKGTXSIZE - occupied);
            expectPositionMetadata(supportedChannels, expected, role.delays, occupied);
            CHECK(fullWarnings == 2 - expected.size() && formatWarnings == 1);
            CHECK(writeAttempts == 0 && status.dropCount == 7);
            finishCase();
        }

        caseName = std::string(role.label) + " station name exceeds the addressee field";
        resetHeaderRoles(allChannels, 0, &role);
        strcpy(role.source, "SERVICE");
        role.ssid = 15;
        role.path = 0;
        seedPositionMetadata(role);
        role.send(headerChannels(1));
        expectQueued(supportedChannels, {});
        CHECK(formatWarnings == 3 && fullWarnings == 0);
        finishCase();
    }
}

static void testHeaderMasks()
{
    const std::string header = "N0CALL-1>APE32L-4::N0CALL-1 :";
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
            if (role.send)
            {
                seedPositionMetadata(role);
                role.send(headerChannels(1));
                expectPositionMetadata(supported, supported ? positionMetadata(header) : Lines{}, role.delays);
            }
            else
            {
                setTempMetadata();
                sendTelemetry_0_metadata();
                expectQueued(supported, supported ? tempMetadata(header) : Lines{});
            }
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
    telemetryNamesTimer.restart(nowMs, 3600000);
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

    // Power Mode C: status starts at zero after each sleep, statOld is retained.
    caseName = "TLM0 counts across deep sleeps";
    reset(INET_CHANNEL);
    config.tml0_data_channel[0] = 5;
    status.dropCount = 40;
    getTelemetry_0();
    CHECK(systemTLM.A1 == 33); // reset() starts both at 7.
    const auto sleep = [] {
        keepTelemetryCounts();
        status.allCount = status.rf2inet = status.inet2rf = status.digiCount = status.dropCount = 0;
    };
    status.dropCount += 2; // not yet reported
    sleep();
    status.dropCount = 3;
    getTelemetry_0();
    CHECK(systemTLM.A1 == 5);
    sleep();
    status.dropCount = 4;
    getTelemetry_0();
    CHECK(systemTLM.A1 == 4);
    // A wake without a report keeps its counts for the next one.
    sleep();
    status.dropCount = 6;
    sleep();
    sleep();
    status.dropCount = 1;
    getTelemetry_0();
    CHECK(systemTLM.A1 == 7);
    finishCase();
}

static void testBatteryVoltage()
{
    caseName = "TLM0 retained voltage ignores Web visibility";
    reset(INET_CHANNEL);
    memset(config.tml0_data_channel, 0, sizeof(config.tml0_data_channel));
    config.tml0_data_channel[0] = 7;
    systemTLM.Sequence = 123;
    for (const bool visible : {false, true})
    {
        drain();
        VBat_Flag = visible;
        VBat = 4.19F;
        getTelemetry_0();
        CHECK(systemTLM.A1 == 41 && VBat_Flag == visible);
        sendTelemetry_0_data();
        expectQueued(INET_CHANNEL, {"N0CALL-1>APE32L:T#123,041,000,000,000,000,00000000"});
    }
    VBat = 0;
    VBat_Flag = false;
    finishCase();
}

static void testCpuTemperature()
{
    caseName = "TLM0 chip temperature";
    reset(INET_CHANNEL);
    memset(config.tml0_data_channel, 0, sizeof(config.tml0_data_channel));
    config.tml0_data_channel[0] = 8;
    systemTLM.Sequence = 123;
    struct Case {
        float temperature;
        bool available;
        uint8_t expected;
    };
    const Case cases[] = {
        {37.9f, true, 37},
        {-10.9f, true, 0},
        {255.9f, true, 255},
        {std::numeric_limits<float>::max(), true, 255},
        {std::numeric_limits<float>::quiet_NaN(), false, 0},
        {std::numeric_limits<float>::quiet_NaN(), true, 0},
        {std::numeric_limits<float>::infinity(), true, 0},
        {40.8f, false, 0},
        {40.8f, true, 40}
    };
    for (const auto &entry : cases)
    {
        drain();
        chipTemperature = entry.temperature;
        temperatureAvailable = entry.available;
        systemTLM.A1 = 199;
        const unsigned before = temperatureReads;
        getTelemetry_0();
        CHECK(temperatureReads == before + 1);
        CHECK(systemTLM.A1 == entry.expected);
        sendTelemetry_0_data();
        char frame[96];
        snprintf(frame, sizeof(frame), "N0CALL-1>APE32L:T#123,%03u,000,000,000,000,00000000",
                 unsigned(entry.expected));
        expectQueued(INET_CHANNEL, {frame});
    }
    chipTemperature = 0;
    temperatureAvailable = true;
    finishCase();
}

static void testPathLookup()
{
    caseName = "shared path mapping";
    resetHeaderRoles(0);
    const char *expected[] = {
        "", "DST1", "DST2", "DST3", "DST4", "TRACE1-1", "TRACE2-2", "TRACE3-3",
        "WIDE1-1", "RFONLY", "RELAY", "GATE", "ECHO", longestPath, "TEST1-1", "TEST2-2", "TEST3-3"
    };
    for (int i = 0; i < int(std::size(expected)); ++i)
    {
        CHECK(fw::aprs::getPathView(i) == expected[i]);
    }
    CHECK(fw::aprs::getPathView(-1) == "WIDE1-1");
    CHECK(fw::aprs::getPathView(17) == "WIDE1-1");
    config.path[0][0] = 0;
    CHECK(fw::aprs::getPathView(13).empty());
    const fw::aprs::TelemetryAddress address{"N0CALL", 1, 13, fw::aprs::getPathView(13), {}};
    char header[40];
    const std::string expectedHeader = "N0CALL-1>APE32L::N0CALL-1 :";
    CHECK(fw::aprs::formatTelemetryHeader(address, true, header, sizeof(header)) == expectedHeader.size());
    CHECK(header == expectedHeader);
    finishCase();
}

static void testFormatterBuffer()
{
    using fw::aprs::formatTelemetryHeader;
    using fw::aprs::formatTelemetryLabels;
    const fw::aprs::TelemetryAddress address{"N0CALL", 1, 5, "TRACE1-1", "AB C"};
    const std::string header = "N0CALL-1>APE32L,TRACE1-1::AB C     :";
    std::string_view fields[13];
    std::fill(std::begin(fields), std::end(fields), "123456789");
    const std::string first = header + "PARM.123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789,123456789 ";
    const std::string second = header + "UNIT.V,,,,,,,,,,,, ";
    std::array<char, sizeof(txQueueType::Info) + 2> storage;
    char *out = storage.data() + 1;
    constexpr size_t capacity = sizeof(txQueueType::Info);
    constexpr char canary = 'X';
    caseName = "metadata formatter reuses caller buffer";
    storage.fill(canary);
    CHECK(formatTelemetryLabels(address, false, fields, out, capacity) == first.size());
    CHECK(out == first);
    std::fill(std::begin(fields), std::end(fields), "");
    fields[0] = "V";
    CHECK(formatTelemetryLabels(address, true, fields, out, capacity) == second.size());
    CHECK(out == second);
    CHECK(formatTelemetryLabels(address, true, fields, out, second.size()) == 0);
    CHECK(out[0] == '\0');
    CHECK(formatTelemetryLabels(address, true, fields, out, capacity) == second.size());
    CHECK(out == second);
    CHECK(storage.front() == canary && storage.back() == canary);
    finishCase();

    for (bool metadata : {false, true})
    {
        const std::string expectedHeader = metadata ? header : "N0CALL-1>APE32L,TRACE1-1:";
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
    }
}

static void expectTlm0Sample(const char *digits, unsigned int sequence)
{
    nowMs += left(telemetryTimer);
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
    CHECK(nowMs == before && left(telemetryTimer) == 600000);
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
    telemetryNamesTimer.restart(nowMs, 3600000);
    telemetryTimer.restart(nowMs, 1);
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
        telemetryNamesTimer.restart(nowMs, 3600000);
        telemetryTimer.restart(nowMs, 1);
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

// Only the station whose settings changed reports again, once for several changes.
static void testReportAgain()
{
    caseName = "changed settings report again";
    reset(INET_CHANNEL);
    // Milliseconds until each schedule is due. One that stays untouched keeps 1.
    using Due = std::vector<uint32_t>;
    MillisTimer *const timers[] = {&tickTimer, &trackerStatusTimer, &igateTimer, &igateStatusTimer, &digiTimer,
                                   &digiStatusTimer, &weatherTimer, &telemetryNamesTimer, &telemetryTimer};
    const auto restart = [&](uint8_t reports) {
        for (auto *timer : timers)
            timer->restart(nowMs, 1);
        tx_interval = 600;
        tx_counter = 7;
        TLM_SEQ = IGATE_TLM_SEQ = DIGI_TLM_SEQ = 41;
        reportAgain(reports);
        takeReports();
        Due due;
        for (const auto *timer : timers)
            due.push_back(left(*timer));
        return due;
    };
    CHECK((restart(AllReports) == Due{10000, 15000, 10000, 15000, 10000, 15000, 1, 20000, 30000}));
    CHECK(tx_counter == 590 && TLM_SEQ == 41);
    CHECK((restart(TrackerReports) == Due{1, 35000, 1, 1, 1, 1, 1, 1, 1}) && tx_counter == 570);
    CHECK((restart(IgateReports) == Due{1, 1, 30000, 35000, 1, 1, 1, 1, 1}) && tx_counter == 7);
    CHECK((restart(DigiReports) == Due{1, 1, 1, 1, 30000, 35000, 1, 1, 1}));
    CHECK((restart(WeatherReport) == Due{1, 1, 1, 1, 1, 1, 30000, 1, 1}));
    CHECK((restart(SystemTelemetry) == Due{1, 1, 1, 1, 1, 1, 1, 20000, 30000}));
    CHECK(restart(IgateNames) == Due(9, 1) && IGATE_TLM_SEQ == 100 && TLM_SEQ == 41 && DIGI_TLM_SEQ == 41);
    CHECK(restart(DigiNames) == Due(9, 1) && DIGI_TLM_SEQ == 100 && IGATE_TLM_SEQ == 41);
    CHECK(restart(TrackerNames) == Due(9, 1) && TLM_SEQ == 100 && DIGI_TLM_SEQ == 41);
    CHECK(restart(0) == Due(9, 1));
    // A login to APRS-IS brings the position of the IGate forward, whatever was asked.
    igateBeaconRequest = true;
    CHECK((restart(IgateReports) == Due{1, 1, 10000, 35000, 1, 1, 1, 1, 1}) && !igateBeaconRequest);
    // A short interval does not wrap, and a number that brings its names already stays.
    tx_interval = 5;
    TLM_SEQ = 200;
    reportAgain(TrackerReports | TrackerNames);
    takeReports();
    CHECK(tx_counter == 0 && TLM_SEQ == 200);
    finishCase();

    // Three changes of a counter with 5 s between them, when the next number is due.
    caseName = "names go out before the first new number";
    reset(INET_CHANNEL);
    config.tlm0_info_interval = 3600;
    telemetryNamesTimer.restart(nowMs, 3000000);
    telemetryTimer.restart(nowMs, 3000);
    Lines sent;
    std::vector<unsigned> seconds;
    for (unsigned second = 0; second < 100; ++second)
    {
        if (second == 0 || second == 5 || second == 10)
        {
            config.tml0_data_channel[0] = second ? 7 : 1;
            strcpy(config.tlm0_PARM[0], second == 10 ? "Battery" : "Wrong");
            reportAgain(SystemTelemetry);
        }
        takeReports();
        tick();
        for (auto &slot : slots)
            if (slot.Channel)
            {
                sent.push_back(slot.Info);
                seconds.push_back(second);
                slot.Channel = 0;
            }
        nowMs += 1000;
    }
    // A schedule is due at its deadline, here on a whole second.
    CHECK((seconds == std::vector<unsigned>{30, 30, 30, 30, 40}));
    // The four records at second 30 can wrap around the circular queue.
    // Check their order from PARM, independently of the first physical slot.
    if (sent.size() == 5)
    {
        const auto end = sent.begin() + 4;
        const auto first = std::find_if(sent.begin(), end, [](const std::string &line) {
            return line.find(":PARM.") != std::string::npos;
        });
        std::rotate(sent.begin(), first, end);
    }
    CHECK(sent.size() == 5 && sent[0].find("PARM.Battery,") != std::string::npos &&
          sent[1].find(":UNIT.") != std::string::npos && sent[2].find(":EQNS.") != std::string::npos &&
          sent[3].find(":BITS.") != std::string::npos && sent[4].find(":T#") != std::string::npos);
    finishCase();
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
    float (&factor)[5];
    float (&offset)[5];
    bool (&average)[5];
    String (*tick)();
    const char *metadataHeader;
    uint8_t mask;
    std::array<uint32_t, 3> metadataDelay;
    char (&parm)[5][10];
    char (&unit)[5][8];
    float (&eqns)[5][3];
};

static const RoleFixture roles[] = {
    {"tracker", "", TLM_SEQ, trkTlmInvCount, config.trk_tlm_interval,
     config.trk_tlm_sensor, config.trk_tlm_precision, config.trk_tlm_factor, config.trk_tlm_offset, config.trk_tlm_avg,
     tickTracker, "N0TRK>APE32L::N0TRK    :", RF_CHANNEL, {5000, 10000, 15000},
     config.trk_tlm_PARM, config.trk_tlm_UNIT, config.trk_tlm_EQNS},
    {"igate", "POS", IGATE_TLM_SEQ, igateTlmInvCount, config.igate_tlm_interval,
     config.igate_tlm_sensor, config.igate_tlm_precision, config.igate_tlm_factor, config.igate_tlm_offset, config.igate_tlm_avg,
     tickIGate, "N0IG>APE32L::N0IG     :", INET_CHANNEL, {3000, 6000, 9000},
     config.igate_tlm_PARM, config.igate_tlm_UNIT, config.igate_tlm_EQNS},
    {"digi", "POS", DIGI_TLM_SEQ, digiTlmInvCount, config.digi_tlm_interval,
     config.digi_tlm_sensor, config.digi_tlm_precision, config.digi_tlm_factor, config.digi_tlm_offset, config.digi_tlm_avg,
     tickDigi, "N0DIG>APE32L::N0DIG    :", RF_CHANNEL | INET_CHANNEL, {6000, 11000, 16000},
     config.digi_tlm_PARM, config.digi_tlm_UNIT, config.digi_tlm_EQNS},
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
        std::fill_n(role.factor, 5, 1.f);
    }
    settingsAvailable = true;
    settingsHeld = settingsBusy = false;
    requestedVersion = 5;
    settingsReads = versionReads = snapshotCopies = 0;
    copiedVersion = 0;
    snapshotBusy = false;
    afterSettingsRead = afterSnapshotCopy = nullptr;
    publication = {};
    publication.revision = 1;
    publication.value.inputsVersion = requestedVersion;
    setVisible(0);
    setVisible(1);
    publication.value.rows[0].sample = -10;
    publication.value.rows[1].sample = 8300;
    for (auto &row : publication.value.rows)
    {
        row.sampledMs = nowMs;
        row.sampleSeconds = 600;
    }
}

static String expectRoleTick(const RoleFixture &role, const char *comment,
                             uint16_t sequence, int intervalCount)
{
    const std::array<uint16_t, 3> before = {TLM_SEQ, IGATE_TLM_SEQ, DIGI_TLM_SEQ};
    const String actual = role.tick();
    CHECK(actual == std::string(role.prefix) + comment);
    CHECK(!settingsHeld);
    CHECK(role.sequence == sequence);
    CHECK(role.intervalCount == intervalCount);
    for (size_t i = 0; i < std::size(roles); ++i)
        if (&roles[i].sequence != &role.sequence)
            CHECK(roles[i].sequence == before[i]);
    return actual;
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


void checkPositionDefinitionRoundtrip(const char *eqns, const char *comment, uint16_t sequence,
                                      const uint16_t *values, size_t count,
                                      const float (&expectedEqns)[5][3]);
void checkPositionLabels(const char *line, bool units, const char *first, const char *second);

static void testRoleMetadataOrder(const RoleFixture &role)
{
    const char *names[] = {"A1", "A2", "", "A4", "A5"};
    const char *units[] = {"V", "", "W", "mV", "C"};
    const float coeff[][3] = {
        {0.125f, 0.00001f, 2.125f}, {0.375f, 0.0001f, 2.375f},
        {-0.25f, 2, -3}, {0.625f, 1.625f, -2.62541f}, {0, 1, -10}
    };
    const char *triples[] = {
        "0.125,0.00001,2.125", "0.375,0.0001,2.375",
        "-0.250,2,-3", "0.625,1.625,-2.62541", "0,1,-10"
    };
    const uint8_t selectors[] = {10, 9, 2, 3, 5};
    const unsigned samples[] = {111, 123, 90, 456, 8280};
    const char *pairs[] = {"\"5", "\"A", "!{", "&\"", "{{"};
    for (unsigned mask = 0; mask < 32; ++mask)
    {
        caseName = std::string(role.name) + " metadata channel map=" + std::to_string(mask);
        resetRoles();
        role.sequence = 100;
        role.intervalCount = 2;
        std::string parm = "PARM.", unit = "UNIT.", eqns = "EQNS.";
        std::string comment = "|\"+";
        unsigned count = 0;
        const float identity[3] = {0, 1, 0};
        float expectedEqns[5][3];
        for (auto &row : expectedEqns)
            memcpy(row, identity, sizeof(row));
        uint16_t values[5];
        for (size_t i = 0; i < 5; ++i)
        {
            strcpy(role.parm[i], names[i]);
            strcpy(role.unit[i], units[i]);
            memcpy(role.eqns[i], coeff[i], sizeof(coeff[i]));
            role.sensors[i] = (mask & (1u << i)) ? selectors[i] : 0;
            publication.value.rows[selectors[i] - 1].sample = samples[i];
            setVisible(selectors[i] - 1);
            if (!role.sensors[i]) continue;
            if (count)
            {
                parm += ',';
                unit += ',';
                eqns += ',';
            }
            parm += names[i];
            unit += units[i];
            eqns += triples[i];
            comment += pairs[i];
            values[count] = samples[i];
            memcpy(expectedEqns[count], coeff[i], sizeof(coeff[i]));
            ++count;
        }
        comment += '|';
        const String actual = expectRoleTick(role, mask ? comment.c_str() : "", mask ? 101 : 100, 0);
        if (!mask)
        {
            CHECK(txIdle());
        }
        else
        {
            parm.append(13 - count, ',');
            unit.append(13 - count, ',');
            for (unsigned i = count; i < 5; ++i)
                eqns += ",0,1,0";
            const Lines expected = {
                role.metadataHeader + parm + " ",
                role.metadataHeader + unit + " ",
                role.metadataHeader + eqns + " "
            };
            expectPositionMetadata(role.mask, expected, role.metadataDelay);
            for (const auto &entry : slots)
            {
                if (entry.Channel && entry.Delay == role.metadataDelay[2])
                    checkPositionDefinitionRoundtrip(entry.Info, actual.c_str() + strlen(role.prefix), 101,
                                                     values, count, expectedEqns);
            }
        }
        CHECK(fullWarnings == 0 && formatWarnings == 0 && writeAttempts == 0);
        finishCase();
    }
}

static void testTrackerPresets()
{
    // The telemetry fields are from the LORA_TRACKER and BUOY presets in src/config/board_defaults.cpp.
    for (bool buoy : {false, true})
    {
        caseName = buoy ? "BUOY preset telemetry" : "LORA_TRACKER preset telemetry";
        resetRoles();
        const auto &role = roles[0];
        role.sequence = 0;
        strcpy(config.trk_mycall, buoy ? "CBBT0" : "0ABC");
        config.trk_ssid = buoy ? 11 : 0;
        config.trk_path = buoy ? 2 : 0;
        config.trk_loc2inet = buoy;
        strcpy(role.parm[0], buoy ? "TEMP" : "BAT");
        strcpy(role.parm[1], buoy ? "BAT" : "SAT");
        strcpy(role.unit[0], buoy ? "\302\260C" : "V");
        strcpy(role.unit[1], buoy ? "V" : "");
        role.precision[0] = 2;
        role.precision[1] = buoy ? 2 : 0;
        role.eqns[0][1] = 0.01f;
        role.eqns[1][1] = buoy ? 0.01f : 1;
        publication.value.rows[0].sample = buoy ? 23.5 : 4.125;
        publication.value.rows[1].sample = buoy ? 4.125 : 7;
        const std::string prefix = buoy ? "CBBT0-11>APE32L-2::CBBT0-11 :" : "0ABC>APE32L::0ABC     :";
        const Lines expected = {
            prefix + (buoy ? "PARM.TEMP,BAT,,,,,,,,,,, " : "PARM.BAT,SAT,,,,,,,,,,, "),
            prefix + (buoy ? "UNIT.\302\260C,V,,,,,,,,,,, " : "UNIT.V,,,,,,,,,,,, "),
            prefix + (buoy ? "EQNS.0,0.010,0,0,0.010,0,0,1,0,0,1,0,0,1,0 "
                           : "EQNS.0,0.010,0,0,1,0,0,1,0,0,1,0,0,1,0 ")
        };
        const String actual = expectRoleTick(role, buoy ? "|!\":l%R|" : "|!\"%R!(|", 1, 0);
        expectPositionMetadata(buoy ? RF_CHANNEL | INET_CHANNEL : RF_CHANNEL,
                               expected, role.metadataDelay);
        const uint16_t values[2] = {uint16_t(buoy ? 2350 : 413), uint16_t(buoy ? 413 : 7)};
        const float expectedEqns[5][3] = {
            {0, 0.01f, 0}, {0, buoy ? 0.01f : 1, 0}, {0, 1, 0}, {0, 1, 0}, {0, 1, 0}
        };
        for (const auto &entry : slots)
        {
            if (!entry.Channel) continue;
            if (entry.Delay == role.metadataDelay[0])
                checkPositionLabels(entry.Info, false, role.parm[0], role.parm[1]);
            else if (entry.Delay == role.metadataDelay[1] && buoy)
                checkPositionLabels(entry.Info, true, role.unit[0], role.unit[1]);
            else if (entry.Delay == role.metadataDelay[2])
                checkPositionDefinitionRoundtrip(entry.Info, actual.c_str(), 1, values, 2, expectedEqns);
        }
        CHECK(fullWarnings == 0 && formatWarnings == 0 && writeAttempts == 0);
        finishCase();
    }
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
    CHECK(settingsReads == 0 && versionReads == 0 && snapshotCopies == 0);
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
    publication.value.visible &= ~(uint16_t{1} << 1);
    expectRoleTick(role, "", 8, 0);
    CHECK(txIdle());
    finishCase();

    // The block has no sign for a missing number, so it goes as a whole.
    caseName = std::string(role.name) + " sample overdue";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    publication.value.rows[1].sampledMs = nowMs - 630001;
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

    caseName = "standing tracker retries its metadata after a busy read, other roles wait";
    resetRoles();
    config.trk_smartbeacon = true;
    tx_interval = config.trk_slowinterval;
    TLM_SEQ = 100;
    trkTlmInvCount = 1;
    settingsBusy = true;
    expectRoleTick(roles[0], "", 100, 1);
    expectRoleTick(roles[1], "", 42, 1);
    expectRoleTick(roles[2], "", 43, 1);
    CHECK(settingsReads == 1 && snapshotCopies == 0 && txIdle());
    settingsBusy = false;
    expectRoleTick(roles[0], "|\"+!!{{|", 101, 0);
    CHECK(settingsReads == 2 && snapshotCopies == 1);
    expectRoleMetadata(roles[0]);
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
            setVisible(selectors[i] - 1);
            publication.value.rows[selectors[i] - 1].sample = samples[i];
            publication.value.rows[selectors[i] - 1].average = 753;
            publication.value.averaged |= uint16_t{1} << (selectors[i] - 1);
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
    publication.value.rows[0].sample = 0.625;
    expectRoleTick(role, "|!)!\"!.\"C.d{{|", 8, 0);
    CHECK(txIdle());
    finishCase();

    caseName = std::string(role.name) + " high light sample with precision five";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    publication.value.rows[0].sample = 0;
    role.offset[0] = -1.5f;
    publication.value.rows[1].sample = 50000;
    role.precision[1] = 5;
    expectRoleTick(role, "|!)!!{{|", 8, 0);
    CHECK(txIdle());
    finishCase();

    // 0.1504 A as 150 mA, and 20.00 degC as 68.0 F: the factor comes before the offset.
    struct Scaled { double sample; float factor, offset; uint8_t precision; const char *pair; };
    for (const Scaled &item : {Scaled{0.1504, 1000, 0, 0, "\"\\"}, {20, 1.8f, 32, 1, "(L"}, {-0.15, -1000, 0, 0, "\"\\"}, {5, 0, 7, 0, "!("}})
    {
        caseName = std::string(role.name) + " factor " + std::to_string(item.factor);
        resetRoles();
        role.sequence = 7;
        role.intervalCount = 2;
        role.sensors[1] = 0;
        role.precision[0] = item.precision;
        role.factor[0] = item.factor;
        role.factor[1] = 0; // Of another channel.
        role.offset[0] = item.offset;
        publication.value.rows[0].sample = item.sample;
        expectRoleTick(role, (std::string("|!)") + item.pair + "|").c_str(), 8, 0);
        CHECK(txIdle());
        finishCase();
    }

    // The value is off by at most half a step. 0.29 * 100 is a little less than 29.
    struct Rounded { double sample; uint8_t precision; const char *pair; };
    for (const Rounded &item : {Rounded{0.29, 2, "!>"}, {0.4, 0, "!!"}, {0.6, 0, "!\""}, {90.6, 0, "\"!"},
                                {-0.4, 0, "!!"}, {-0.6, 0, "!!"}, {-20, 0, "!!"},
                                {8279.4, 0, "{z"}, {8279.6, 0, "{{"}, {8280.4, 0, "{{"}, {8280.6, 0, "{{"}})
    {
        caseName = std::string(role.name) + " nearest step to " + std::to_string(item.sample);
        resetRoles();
        role.sequence = 7;
        role.intervalCount = 2;
        role.sensors[1] = 0;
        role.precision[0] = item.precision;
        publication.value.rows[0].sample = item.sample;
        expectRoleTick(role, (std::string("|!)") + item.pair + "|").c_str(), 8, 0);
        CHECK(txIdle());
        finishCase();
    }

    caseName = std::string(role.name) + " missing sample after sensor read failure";
    resetRoles();
    role.sequence = 100;
    role.intervalCount = 2;
    publication.value.rows[1].sample = std::numeric_limits<double>::quiet_NaN();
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

    caseName = std::string(role.name) + " next report after a missing value";
    resetRoles();
    role.sequence = 8;
    role.intervalCount = 2;
    role.sensors[1] = 0;
    expectRoleTick(role, "|!*!!|", 9, 0);
    CHECK(txIdle());
    finishCase();
}

static const RoleFixture *mutatingRole = nullptr;

static void mutateMapping()
{
    assert(!settingsHeld);
    auto &role = *mutatingRole;
    memset(role.sensors, 0, sizeof(role.sensors));
    role.sensors[3] = 1;
    role.precision[0] = 2;
    role.precision[1] = 3;
    role.factor[0] = role.factor[1] = 3;
    role.offset[0] = 75;
    role.offset[1] = -80;
}

static void mutatePublication()
{
    assert(!settingsHeld);
    ++publication.revision;
    publication.value.rows[0].sample = 11;
    publication.value.rows[1].sample = 22;
    publication.value.visible = 1;
}

static void changeInputs()
{
    assert(!settingsHeld);
    ++requestedVersion;
    ++publication.revision;
    publication.value.inputsVersion = requestedVersion;
}

static void testRoleSnapshots(const RoleFixture &role)
{
    caseName = std::string(role.name) + " one settings read and one snapshot copy";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    publication.value.rows[0].sample = 2.5;
    publication.value.rows[1].sample = 3.5;
    role.precision[0] = 1;
    role.offset[0] = role.offset[1] = 1.5f;
    mutatingRole = &role;
    afterSettingsRead = mutateMapping;
    afterSnapshotCopy = mutatePublication;
    expectRoleTick(role, "|!)!I!&|", 8, 0);
    CHECK(!afterSettingsRead && !afterSnapshotCopy);
    CHECK(role.sensors[3] == 1 && role.sensors[0] == 0);
    CHECK(publication.revision == 2 && publication.value.rows[0].sample == 11);
    CHECK(settingsReads == 1 && versionReads == 1 && snapshotCopies == 1);
    CHECK(copiedVersion == requestedVersion);
    role.intervalCount = 2;
    expectRoleTick(role, "|!*!,|", 9, 0);
    CHECK(settingsReads == 2 && versionReads == 2 && snapshotCopies == 2);
    CHECK(txIdle());
    finishCase();

    caseName = std::string(role.name) + " inputs republished after capture";
    resetRoles();
    role.sequence = 100;
    role.intervalCount = 2;
    afterSettingsRead = changeInputs;
    expectRoleTick(role, "", 101, 0);
    CHECK(!afterSettingsRead && copiedVersion == requestedVersion - 1);
    CHECK(settingsReads == 1 && versionReads == 1 && snapshotCopies == 1);
    expectRoleMetadata(role);
    role.intervalCount = 2;
    expectRoleTick(role, "|\",!!{{|", 102, 0);
    CHECK(copiedVersion == requestedVersion);
    finishCase();

    caseName = std::string(role.name) + " settings busy";
    resetRoles();
    role.sequence = 100;
    role.intervalCount = 2;
    settingsBusy = true;
    expectRoleTick(role, "", 100, 2);
    expectRoleTick(role, "", 100, 2);
    CHECK(settingsReads == 2 && versionReads == 0 && snapshotCopies == 0);
    CHECK(txIdle());
    settingsBusy = false;
    expectRoleTick(role, "|\"+!!{{|", 101, 0);
    expectRoleMetadata(role);
    finishCase();

    caseName = std::string(role.name) + " settings busy on retained sequence zero";
    resetRoles();
    role.sequence = 0;
    role.intervalCount = 0;
    settingsBusy = true;
    expectRoleTick(role, "", 0, 0);
    CHECK(settingsReads == 1 && versionReads == 0 && snapshotCopies == 0);
    CHECK(txIdle());
    settingsBusy = false;
    expectRoleTick(role, "|!\"!!{{|", 1, 0);
    expectRoleMetadata(role);
    finishCase();

    caseName = std::string(role.name) + " immutable boot settings";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    settingsAvailable = false;
    publication.value.inputsVersion = 1;
    expectRoleTick(role, "|!)!!{{|", 8, 0);
    CHECK(settingsReads == 1 && versionReads == 1 && snapshotCopies == 1);
    CHECK(copiedVersion == 1 && txIdle());
    publication.revision = 0;
    role.intervalCount = 2;
    expectRoleTick(role, "", 9, 0);
    CHECK(settingsReads == 2 && versionReads == 2 && snapshotCopies == 2);
    CHECK(copiedVersion == 1 && txIdle());
    finishCase();

    for (auto readStatus : {fw::data::ReadStatus::Busy, fw::data::ReadStatus::Empty,
                        fw::data::ReadStatus::ConfigChanged})
    {
        caseName = std::string(role.name) + " unavailable publication " +
                   std::to_string(static_cast<int>(readStatus));
        resetRoles();
        role.sequence = 100;
        role.intervalCount = 2;
        snapshotBusy = readStatus == fw::data::ReadStatus::Busy;
        if (readStatus == fw::data::ReadStatus::Empty)
            publication.revision = 0;
        if (readStatus == fw::data::ReadStatus::ConfigChanged)
            ++publication.value.inputsVersion;
        expectRoleTick(role, "", 101, 0);
        CHECK(settingsReads == 1 && versionReads == 1 && snapshotCopies == 1);
        expectRoleMetadata(role);
        CHECK(status.dropCount == 7);
        snapshotBusy = false;
        publication.revision = 1;
        publication.value.inputsVersion = requestedVersion;
        role.intervalCount = 2;
        expectRoleTick(role, "|\",!!{{|", 102, 0);
        CHECK(settingsReads == 2 && versionReads == 2 && snapshotCopies == 2);
        expectRoleMetadata(role);
        finishCase();
    }

    caseName = std::string(role.name) + " no accepted input version";
    resetRoles();
    role.sequence = 100;
    role.intervalCount = 2;
    requestedVersion = 0;
    expectRoleTick(role, "", 101, 0);
    CHECK(settingsReads == 1 && versionReads == 1 && snapshotCopies == 1);
    CHECK(copiedVersion == 0);
    expectRoleMetadata(role);
    finishCase();

    caseName = std::string(role.name) + " metadata queue full with valid publication";
    resetRoles();
    role.sequence = 100;
    role.intervalCount = 2;
    for (unsigned i = 0; i < PKGTXSIZE; ++i)
        assert(pkgTxPush(filler.c_str(), filler.size(), 0, INET_CHANNEL));
    expectRoleTick(role, "|\"+!!{{|", 101, 0);
    CHECK(settingsReads == 1 && versionReads == 1 && snapshotCopies == 1);
    CHECK(fullWarnings == 3 && formatWarnings == 0 && status.dropCount == 7);
    CHECK(writeAttempts == 0);
    for (const auto &entry : slots)
        CHECK(entry.Channel == INET_CHANNEL && entry.Info == filler);
    finishCase();

    caseName = std::string(role.name) + " no configured channels avoids publication";
    resetRoles();
    role.sequence = 7;
    role.intervalCount = 2;
    memset(role.sensors, 0, sizeof(role.sensors));
    expectRoleTick(role, "", 7, 0);
    CHECK(settingsReads == 1 && versionReads == 0 && snapshotCopies == 0);
    CHECK(txIdle());
    finishCase();
}

void testSystemFormatter();
void testBase91Encoder();
void testEqnsPrecision();

uint8_t getState(int ch);

static void testConcurrentCounts()
{
    // The two producers span a wrap. The reports together must count every event.
    statOld.allCount = UINT32_MAX - 50;
    status.allCount = statOld.allCount;
    Sleep_Activate = ACTIVATE_WIFI | ACTIVATE_TRACKER;
    const auto produce = [](uint8_t mask) {
        for (unsigned i = 0; i < 100; ++i)
            ++status.allCount;
        Sleep_Activate.fetch_and(static_cast<uint8_t>(~mask));
    };
    std::thread network(produce, ACTIVATE_WIFI);
    std::thread tracker(produce, ACTIVATE_TRACKER);
    unsigned counted = 0;
    for (int i = 0; i < 200 && Sleep_Activate.load(); ++i)
        counted += getState(1);
    network.join();
    tracker.join();
    counted += getState(1);
    assert(!Sleep_Activate.load() && counted == 200 && getState(1) == 0);
    status.allCount = statOld.allCount = 0;
}

int main()
{
    testConcurrentCounts();
    txQueue = slots;
    testPrecisionRoles();
    fflush(stdout);
    caseName = "TLM0 bounded formatter";
    testSystemFormatter();
    finishCase();
    caseName = "Base91 bounded encoder and decoder";
    testBase91Encoder();
    finishCase();
    caseName = "EQNS decimal precision and reuse";
    testEqnsPrecision();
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
    testBatteryVoltage();
    testCpuTemperature();
    testPathLookup();
    testFormatterBuffer();
    testTlm0Sequence();
    testReportAgain();
    for (const auto &role : roles)
        testRoleSequence(role);
    testRoleInteractions();
    for (const auto &role : roles)
        testRoleMetadataOrder(role);
    testTrackerPresets();
    for (const auto &role : roles)
        testRolePairs(role);
    for (const auto &role : roles)
        testRoleSnapshots(role);
#ifdef RF2
    constexpr unsigned radios = 2;
#else
    constexpr unsigned radios = 1;
#endif
    printf("Telemetry slots=%d radios=%u passed=%u failed=%u\n", PKGTXSIZE, radios, passed, failed);
    return failed ? 1 : 0;
}
